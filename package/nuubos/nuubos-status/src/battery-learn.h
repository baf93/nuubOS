/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Self-learning battery curve (Beacon nightly 4, open-items "NO NIGHTLY
 * 5"). The model curves of battery-estimate.h were fitted on one rundown
 * each; cells age and loads differ. After a boot, statusd reads its own
 * battery log and learns from the last discharge ONLY when it is a long,
 * complete run measured with the PMIC's discharge current:
 *   - on battery throughout (sleeps and reboots allowed: no charge is
 *     counted across them), ended by the shutdown of an empty battery (the
 *     next sample is another boot that charges or was charged while off,
 *     or the log ends there);
 *   - started at >= 90 % and ended at <= 10 % of the curve in use;
 *   - >= 90 min awake and >= 800 mAh counted (current_ma).
 * Charge level along the run = start level x remaining counted mAh /
 * total mAh. For every 5 % point of the curve the median open-circuit
 * estimate (loaded + 30 mV, as battery_estimate_update) of the samples
 * within +-2.5 % is the run's voltage; the curve moves 30 % of the way
 * towards it, never more than 80 mV from the model's curve, and stays
 * strictly rising. Knulli's BatteryPlus overestimated after learning
 * from wrong anchors (knulli-linux#124): hence complete runs only, small
 * steps, a bound around the model, and a reset (the file is deleted by
 * Restore Defaults).
 *
 * State: /state/battery-curve.conf
 *   model=<device-tree model>
 *   runs=<runs learned>
 *   last_run=<time of the first sample of the last run learned>
 *   curve=<21 mV values for 0, 5, ... 100 %>
 *
 * Header-only, host test tests/battery-learn.c.
 */
#ifndef NUUBOS_BATTERY_LEARN_H
#define NUUBOS_BATTERY_LEARN_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LEARN_POINTS 21
#define LEARN_MIN_AWAKE_S 5400
#define LEARN_MIN_MAH 800.0
#define LEARN_MAX_GAP_S 300
#define LEARN_RATE 0.30
#define LEARN_BOUND_MV 80
#define LEARN_MAX_SAMPLES 4096

struct learn_sample {
    long long boot_s;
    int mv, ma;
    char time[24];
};

struct learn_state {
    int runs;
    char last_run[24];
    int curve[LEARN_POINTS]; /* mV at 0, 5, ... 100 % */
};

static inline int learn_pct_of(const int curve[LEARN_POINTS], double mv)
{
    int i;

    if (mv <= curve[0])
        return 0;
    for (i = 1; i < LEARN_POINTS; i++)
        if (mv <= curve[i])
            return (int)((i - 1) * 5 + 5.0 * (mv - curve[i - 1]) / (curve[i] - curve[i - 1]) + 0.5);
    return 100;
}

static int learn_cmp_int(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

/*
 * Learn from the log text (battery.csv). model: the model's curve (the
 * bound), st: the learned state (curve = the one in use). Returns 1 when
 * st changed, 0 otherwise.
 */
/* One log line: 1 when it is a sample. */
static inline int learn_line(const char *p, size_t len, struct learn_sample *out, int *discharging)
{
    char line[256], status[32];
    int gauge, shown;

    if (len >= sizeof(line) || *p == '#')
        return 0;
    memcpy(line, p, len);
    line[len] = '\0';
    if (sscanf(line, "%*[^,],%lld,%31[^,],%d,%d,%d,%d", &out->boot_s, status, &gauge, &shown, &out->mv, &out->ma) != 6)
        return 0;
    *discharging = strcmp(status, "Discharging") == 0;
    snprintf(out->time, sizeof(out->time), "%.*s", (int)strcspn(line, ","), line);
    return 1;
}

/*
 * Learn from the log text (battery.csv). model: the model's curve (the
 * bound), st: the learned state (curve = the one in use). Returns 1 when
 * st changed, 0 otherwise.
 */
static inline int battery_learn(const char *log, const int model[LEARN_POINTS], struct learn_state *st)
{
    static struct learn_sample s[LEARN_MAX_SAMPLES];
    static int vals[LEARN_MAX_SAMPLES];
    static double level[LEARN_MAX_SAMPLES];
    struct learn_sample x;
    int n = 0, i, k, dis, idx = 0, in_run = 0, begin = 0, first = -1, last = -1;
    long long prev_boot = -1;
    const char *p;
    double total = 0, cum, awake = 0, start_level;

    /* Pass 1: the last complete discharge run. A run goes on across
     * reboots on battery (deploys, restarts: no charge is counted across
     * a boot); it is complete when it ends in a shutdown: the next sample
     * is another boot that charges or was charged while off (voltage up
     * by > 100 mV), or the log ends on battery. A charger in the same
     * boot ends it incomplete (unplugged before empty). */
    {
        int prev_mv = 0;

        for (p = log; p && *p;) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);

            if (learn_line(p, len, &x, &dis)) {
                int new_boot = prev_boot >= 0 && x.boot_s < prev_boot;

                if (in_run && new_boot && (!dis || x.mv > prev_mv + 100)) {
                    first = begin, last = idx - 1;
                    in_run = 0;
                }
                if (!dis)
                    in_run = 0;
                else if (!in_run)
                    in_run = 1, begin = idx;
                prev_boot = x.boot_s;
                prev_mv = x.mv;
                idx++;
            }
            p = e ? e + 1 : NULL;
        }
    }
    if (in_run)
        first = begin, last = idx - 1;
    if (first < 0 || last - first < 2)
        return 0;
    /* Pass 2: its samples. */
    idx = 0;
    for (p = log; p && *p && idx <= last;) {
        const char *e = strchr(p, '\n');
        size_t len = e ? (size_t)(e - p) : strlen(p);

        if (learn_line(p, len, &x, &dis)) {
            if (idx >= first && n < LEARN_MAX_SAMPLES)
                s[n++] = x;
            idx++;
        }
        p = e ? e + 1 : NULL;
    }
    if (n < 3 || !strcmp(st->last_run, s[0].time))
        return 0;

    /* Counted charge, awake time. */
    for (i = 1; i < n; i++) {
        long long dt = s[i].boot_s - s[i - 1].boot_s;

        if (dt <= 0 || dt > LEARN_MAX_GAP_S)
            continue;
        if (s[i].ma <= 0 || s[i - 1].ma <= 0)
            return 0; /* no discharge current: nothing to count with */
        total += (s[i].ma + s[i - 1].ma) / 2.0 * (double)dt / 3600.0;
        awake += (double)dt;
    }
    if (awake < LEARN_MIN_AWAKE_S || total < LEARN_MIN_MAH)
        return 0;
    start_level = learn_pct_of(st->curve, s[0].mv + 30);
    if (start_level < 90 || learn_pct_of(st->curve, s[n - 1].mv + 30) > 10)
        return 0;

    cum = 0;
    level[0] = start_level;
    for (i = 1; i < n; i++) {
        long long dt = s[i].boot_s - s[i - 1].boot_s;

        if (dt > 0 && dt <= LEARN_MAX_GAP_S)
            cum += (s[i].ma + s[i - 1].ma) / 2.0 * (double)dt / 3600.0;
        level[i] = start_level * (total - cum) / total;
    }

    /* Move each point towards the run's median voltage at that level. */
    {
        int next[LEARN_POINTS];

        for (k = 0; k < LEARN_POINTS; k++) {
            int m = 0;
            double target = k * 5.0;

            next[k] = st->curve[k];
            for (i = 0; i < n; i++)
                if (level[i] >= target - 2.5 && level[i] <= target + 2.5)
                    vals[m++] = s[i].mv + 30;
            if (m >= 3) {
                int med;

                qsort(vals, (size_t)m, sizeof(int), learn_cmp_int);
                med = vals[m / 2];
                next[k] = (int)(st->curve[k] + LEARN_RATE * (med - st->curve[k]) + (med > st->curve[k] ? 0.5 : -0.5));
            }
            if (next[k] > model[k] + LEARN_BOUND_MV)
                next[k] = model[k] + LEARN_BOUND_MV;
            if (next[k] < model[k] - LEARN_BOUND_MV)
                next[k] = model[k] - LEARN_BOUND_MV;
        }
        for (k = 1; k < LEARN_POINTS; k++)
            if (next[k] <= next[k - 1])
                next[k] = next[k - 1] + 1;
        memcpy(st->curve, next, sizeof(next));
    }
    st->runs++;
    snprintf(st->last_run, sizeof(st->last_run), "%s", s[0].time);
    return 1;
}

/* The learned state of this model from text; 0 when absent or another
 * model's. */
static inline int battery_learn_parse(const char *text, const char *model, struct learn_state *st)
{
    const char *m = strstr(text, "model="), *r = strstr(text, "runs="), *l = strstr(text, "last_run="),
               *c = strstr(text, "curve=");
    char mline[128];
    int k;

    if (!m || !r || !l || !c)
        return 0;
    snprintf(mline, sizeof(mline), "%.*s", (int)strcspn(m + 6, "\n"), m + 6);
    if (strcmp(mline, model))
        return 0;
    st->runs = atoi(r + 5);
    snprintf(st->last_run, sizeof(st->last_run), "%.*s", (int)strcspn(l + 9, "\n"), l + 9);
    c += 6;
    for (k = 0; k < LEARN_POINTS; k++) {
        char *end;

        st->curve[k] = (int)strtol(c, &end, 10);
        if (end == c || (k > 0 && st->curve[k] <= st->curve[k - 1]))
            return 0;
        c = *end == ',' ? end + 1 : end;
    }
    return 1;
}

static inline void battery_learn_format(const struct learn_state *st, const char *model, char *out, size_t size)
{
    size_t o;
    int k;

    o = (size_t)snprintf(out, size, "model=%s\nruns=%d\nlast_run=%s\ncurve=", model, st->runs, st->last_run);
    for (k = 0; k < LEARN_POINTS && o < size; k++)
        o += (size_t)snprintf(out + o, size - o, k ? ",%d" : "%d", st->curve[k]);
    if (o < size)
        snprintf(out + o, size - o, "\n");
}

#define BATTERY_CURVE_FILE "/state/battery-curve.conf"

/* The learned state for this model from the file's text (NULL: none), kept
 * within the bound around the model's curve (`base`, mV for 0, 5, ... 100 %;
 * an update may have brought a newer one). For statusd and the charge screen. */
static inline void battery_learn_open(const char *text, const char *model, const int base[LEARN_POINTS],
                                      struct learn_state *st)
{
    int k;

    memset(st, 0, sizeof(*st));
    memcpy(st->curve, base, sizeof(st->curve));
    if (text && !battery_learn_parse(text, model, st)) {
        memset(st, 0, sizeof(*st));
        memcpy(st->curve, base, sizeof(st->curve));
    }
    for (k = 0; k < LEARN_POINTS; k++) {
        if (st->curve[k] > base[k] + LEARN_BOUND_MV)
            st->curve[k] = base[k] + LEARN_BOUND_MV;
        if (st->curve[k] < base[k] - LEARN_BOUND_MV)
            st->curve[k] = base[k] - LEARN_BOUND_MV;
        if (k > 0 && st->curve[k] <= st->curve[k - 1])
            st->curve[k] = st->curve[k - 1] + 1;
    }
}

#endif
