/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Self-learning battery curve (Beacon nightly 4, reworked for RC1). The
 * model curves of battery-estimate.h come from one console each; cells age.
 * Once per boot statusd reads its own battery log and learns from the last
 * complete discharge:
 *   - on battery throughout (sleeps and reboots allowed) and closed: the
 *     next sample is another boot that charges or was charged while off. A
 *     log that just ends on battery is not closed yet (a restart at 8 % is
 *     not an empty battery): it is learned after the next charge;
 *   - started at >= 75 % and ended at <= 10 % of the curve in use (75: a
 *     charge limit of 80 % must not switch the learning off);
 *   - >= 90 min awake, <= 10 points lost across the sleeps, no rise of
 *     more than 100 mV across a sleep (charged meanwhile).
 * The AXP717 cannot measure the current on battery (its reading stays at
 * ~390 mA whatever the load), so the use is time awake weighed with what
 * the log knows of the load, learn_use(): an hour in a game takes about
 * two and a half times an hour in Home. Charge level along the run: from
 * the start level to the end level in proportion to the use; the end is 0
 * when the voltage says empty. For every 5 % point the median open-circuit
 * estimate (loaded + 30 mV, as battery_estimate_update) of the samples
 * within +-2.5 % is the run's voltage; the curve moves 30 % of the way
 * towards it, never more than 80 mV from the model's curve, and stays
 * strictly rising. A run that disagrees by more than 25 points anywhere is
 * dropped whole. Knulli's BatteryPlus overestimated after learning
 * from wrong anchors (knulli-linux#124): hence complete runs only, small
 * steps, a bound around the model, and a reset (the file is deleted by
 * Restore Defaults).
 *
 * State: /state/battery-curve.conf
 *   model=<device-tree model>
 *   runs=<runs learned>
 *   last_run=<time of the last sample of the last run learned (nightly
 *             4 and 5: of its first)>
 *   curve=<21 mV values for 0, 5, ... 100 %>
 *
 * Header-only, host test tests/battery-learn.c.
 */
#ifndef NUUBOS_BATTERY_LEARN_H
#define NUUBOS_BATTERY_LEARN_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "battery-estimate.h"

#define LEARN_POINTS 21
#define LEARN_MIN_AWAKE_S 5400
#define LEARN_MIN_START 75
#define LEARN_MAX_END 10
#define LEARN_MAX_SLEEP_LOSS 10
#define LEARN_MAX_OFF 25
#define LEARN_RISE_MV 100  /* more than a cell recovers at rest */
#define LEARN_EMPTY_MV 3300 /* loaded: ended here = empty */
#define LEARN_MAX_GAP_S 300
#define LEARN_RATE 0.30
#define LEARN_BOUND_MV 80
#define LEARN_MAX_SAMPLES 4096
#define LEARN_MAX_RUNS 16

struct learn_sample {
    long long boot_s;
    int mv;
    double use; /* power, 1 = the console idle in Home */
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
 * Power relative to an idle console with the screen dim, fitted on the
 * CubeXX's log (2026-12-17/28: ~6 %/h idle, ~8 %/h at backlight 20,
 * ~15.5 %/h at backlight 80 with a load of 2.7). Only its ratios count.
 */
static inline double learn_use(int backlight, double load)
{
    if (backlight < 0)
        backlight = 0;
    if (load < 0)
        load = 0;
    return 1.0 + backlight / 120.0 + 0.3 * (load > 4 ? 4 : load);
}

/* One log line: 1 when it is a sample. */
static inline int learn_line(const char *p, size_t len, struct learn_sample *out, int *discharging)
{
    char line[256], status[32];
    int gauge, shown, ma, backlight = 0;
    double load = 0;

    if (len >= sizeof(line) || *p == '#')
        return 0;
    memcpy(line, p, len);
    line[len] = '\0';
    if (sscanf(line, "%*[^,],%lld,%31[^,],%d,%d,%d,%d,%*d,%*d,%d,%lf", &out->boot_s, status, &gauge, &shown,
               &out->mv, &ma, &backlight, &load) < 6 || out->mv <= 0)
        return 0;
    out->use = learn_use(backlight, load);
    /* the voltage under the usual load: + 30 mV is right for it below */
    out->mv += (int)(battery_load_uv(load) / 1000);
    *discharging = strcmp(status, "Discharging") == 0;
    snprintf(out->time, sizeof(out->time), "%.*s", (int)strcspn(line, ","), line);
    return 1;
}

/* One closed run, samples first..last of the log: 1 learned, 0 not fit for
 * it, -1 learned before (the older ones too then). */
static inline int learn_run(const char *log, int first, int last, const int model[LEARN_POINTS],
                            struct learn_state *st)
{
    static struct learn_sample s[LEARN_MAX_SAMPLES];
    static int vals[LEARN_MAX_SAMPLES];
    static double level[LEARN_MAX_SAMPLES];
    struct learn_sample x;
    int n = 0, i, k, dis, idx = 0;
    const char *p;
    double total = 0, cum, awake = 0, start_level, end_level, slept = 0;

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
    /* Learned already (by its end: the log's rotation cuts the start). */
    if (n < 3 || !strcmp(st->last_run, s[n - 1].time) || !strcmp(st->last_run, s[0].time))
        return n < 3 ? 0 : -1;

    /* The use, the time awake, what the sleeps took. */
    for (i = 1; i < n; i++) {
        long long dt = s[i].boot_s - s[i - 1].boot_s;

        if (dt <= 0 || dt > LEARN_MAX_GAP_S) {
            int lost = learn_pct_of(st->curve, s[i - 1].mv + 30) - learn_pct_of(st->curve, s[i].mv + 30);

            if (lost > 0)
                slept += lost;
            continue;
        }
        total += (s[i].use + s[i - 1].use) / 2.0 * (double)dt;
        awake += (double)dt;
    }
    if (awake < LEARN_MIN_AWAKE_S || slept > LEARN_MAX_SLEEP_LOSS)
        return 0;
    start_level = learn_pct_of(st->curve, s[0].mv + 30);
    end_level = learn_pct_of(st->curve, s[n - 1].mv + 30);
    if (start_level < LEARN_MIN_START || end_level > LEARN_MAX_END)
        return 0;
    if (s[n - 1].mv <= LEARN_EMPTY_MV)
        end_level = 0;

    cum = 0;
    level[0] = start_level;
    for (i = 1; i < n; i++) {
        long long dt = s[i].boot_s - s[i - 1].boot_s;

        if (dt > 0 && dt <= LEARN_MAX_GAP_S)
            cum += (s[i].use + s[i - 1].use) / 2.0 * (double)dt;
        level[i] = start_level - (start_level - end_level) * cum / total;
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
                if (abs(learn_pct_of(st->curve, med) - k * 5) > LEARN_MAX_OFF)
                    return 0;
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
    snprintf(st->last_run, sizeof(st->last_run), "%s", s[n - 1].time);
    return 1;
}
/*
 * Learn from the log text (battery.csv). model: the model's curve (the
 * bound), st: the learned state (curve = the one in use). The newest closed
 * run that is fit for it counts. Returns 1 when st changed, 0 otherwise.
 */
static inline int battery_learn(const char *log, const int model[LEARN_POINTS], struct learn_state *st)
{
    struct learn_sample x;
    int runs[LEARN_MAX_RUNS][2], count = 0;
    int dis, idx = 0, in_run = 0, begin = 0, k;
    long long prev_boot = -1;
    const char *p;

    /* The closed runs (see above). A charger in the same boot
     * ends it incomplete (unplugged before empty). */
    {
        int prev_mv = 0;

        for (p = log; p && *p;) {
            const char *e = strchr(p, '\n');
            size_t len = e ? (size_t)(e - p) : strlen(p);

            if (learn_line(p, len, &x, &dis)) {
                int new_boot = prev_boot >= 0 && x.boot_s < prev_boot;

                if (in_run && new_boot && (!dis || x.mv > prev_mv + LEARN_RISE_MV)) {
                    if (idx - begin >= LEARN_MIN_AWAKE_S / 60 / 2) {
                        runs[count % LEARN_MAX_RUNS][0] = begin;
                        runs[count % LEARN_MAX_RUNS][1] = idx - 1;
                        count++;
                    }
                    in_run = 0;
                } else if (in_run && dis && x.boot_s - prev_boot > LEARN_MAX_GAP_S &&
                           x.mv > prev_mv + LEARN_RISE_MV) {
                    in_run = 0; /* charged while asleep */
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
    for (k = count - 1; k >= 0 && k >= count - LEARN_MAX_RUNS; k--) {
        int rc = learn_run(log, runs[k % LEARN_MAX_RUNS][0], runs[k % LEARN_MAX_RUNS][1], model, st);

        if (rc != 0)
            return rc > 0;
    }
    return 0;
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
