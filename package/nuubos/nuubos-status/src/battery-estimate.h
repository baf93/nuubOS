/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * Voltage-based battery percentage (Beacon nightly 2, user decision
 * 2026-12-12, Discord TraceFractal "BatteryPlus"). The AXP717 fuel gauge
 * jumps: it re-learns 100 % when a charge ends at the 4.1 V sleep/power-off
 * cap (4.04 V unplugged shown as 100 %) and moves in steps. The cell voltage
 * is steadier, once corrected for the current through the cell:
 *   - on the charger the PMIC measures the charge current (current_now):
 *     open-circuit voltage ~ V - I * R;
 *   - on battery there is no discharge-current ADC (platform.md): a typical
 *     handheld load (~0.35 A) is assumed, V + 30 mV, and 7 mV more or less
 *     for each unit of load average around the usual 1.25: three consoles'
 *     logs, a minute against the next (CubeXX, two RG34XX SP, 2026-12-29).
 * R ~ 0.08 ohm: an RG34XX SP report (4.186 V charging at 1.486 A, 4.039 V
 * right after unplugging under ~0.35 A: 147 mV over 1.84 A) and the CubeXX
 * (3.96 V at 1.98 A, 3.81 V a few seconds after the charge stopped, some
 * of it relaxation). The open-circuit voltage goes through the
 * model's curve, smoothed over ~10 minutes; the shown value never rises on
 * battery and never falls on the charger (charging or resting there), and is
 * held for a few minutes
 * after unplugging, waking up and restarting while the cell settles (the
 * last value given out goes on, battery_estimate_resume). "Full" at the end of a charge
 * is 100 %. Without a voltage reading the gauge's own value is used.
 *
 * Header-only so statusd and the charge screen give the same number.
 */
#ifndef NUUBOS_BATTERY_ESTIMATE_H
#define NUUBOS_BATTERY_ESTIMATE_H

#include <stdbool.h>
#include <string.h>

/* The gauge's own value everywhere instead (no UI, for testers). */
#define GAUGE_ONLY_FILE "/state/battery-gauge-only"
#define BATTERY_R_MOHM 80
#define BATTERY_LOAD_COMP_UV 30000
#define BATTERY_LOAD_UV 7000
#define BATTERY_LOAD_USUAL 1.25
#define BATTERY_UNPLUG_HOLD_S 180
/* Longer than this without a sample (sleep): the last value stands for
 * BATTERY_SETTLE_S while a faster smoothing finds the new level, unless
 * it is more than BATTERY_FAR points away or the battery was charged. */
#define BATTERY_GAP_S 600
#define BATTERY_SETTLE_S 180
#define BATTERY_SETTLE_TAU_S 60.0
#define BATTERY_FAR 15
/* Near empty nothing is held: the warnings must come. */
#define BATTERY_LOW 10
/* Smoothing time constant: a load peak (a heavy scene) moves it little. */
#define BATTERY_TAU_S 600.0

enum battery_flow { BATTERY_DISCHARGING, BATTERY_CHARGING, BATTERY_FULL, BATTERY_IDLE };

struct battery_estimate {
    bool started;
    double ocv_uv;             /* smoothed open-circuit voltage */
    int shown;                 /* last percentage given out */
    enum battery_flow flow;    /* flow of the last sample */
    long long hold_until_s;    /* no decrease before this time (after unplug) */
    long long last_s;          /* time of the last sample */
    long long settle_until_s;  /* fast smoothing before this time */
    long long moved_s;         /* last time shown moved or was right */
    int gauge;                 /* the gauge at the last sample */
    double load_uv;            /* battery_estimate_load(); 0: the usual load */
    bool resumed;              /* shown and gauge are from before a restart */
    /* the model's curve (battery_curve_for_model); NULL: the generic one */
    const int (*curve)[2];
    int curve_n;
};

/*
 * Models without a curve of their own: the mean of the four fitted below.
 * They read alike (within ~50 mV in the lower half for three of them, the
 * RG40XX V up to 180 mV higher), while a textbook 4.2 V curve, used until
 * nightly 5, read ~5 % at half charge on all of them.
 */
static const int battery_ocv_curve[][2] = {
    { 3108, 0 }, { 3365, 5 }, { 3415, 10 }, { 3463, 15 }, { 3504, 20 },
    { 3534, 25 }, { 3560, 30 }, { 3585, 35 }, { 3610, 40 }, { 3639, 45 },
    { 3664, 50 }, { 3688, 55 }, { 3722, 60 }, { 3766, 65 }, { 3816, 70 },
    { 3864, 75 }, { 3911, 80 }, { 3963, 85 }, { 4011, 90 }, { 4058, 95 },
    { 4118, 100 },
};

/*
 * Anbernic RG CubeXX, fitted on a full rundown (2026-12-17: 100 % to the
 * shutdown in 6 h 32 min, backlight 80, video + busy cores, ~constant load;
 * charge level = remaining time on battery). Its values are the open-circuit
 * estimate this code makes on battery (loaded voltage + 30 mV). The cell
 * spends the whole second half of its charge between 3.61 and 3.12 V, where
 * a textbook curve read 0-5 % (50 % shown as 6 %). Checked on 11 days of
 * mixed use (2026-12-28, 28 runs joined): within 5 points everywhere.
 */
static const int battery_curve_cubexx[][2] = {
    { 3120, 0 }, { 3350, 5 }, { 3400, 10 }, { 3450, 15 }, { 3485, 20 },
    { 3510, 25 }, { 3530, 30 }, { 3555, 35 }, { 3570, 40 }, { 3590, 45 },
    { 3615, 50 }, { 3640, 55 }, { 3680, 60 }, { 3745, 65 }, { 3810, 70 },
    { 3845, 75 }, { 3905, 80 }, { 3960, 85 }, { 4015, 90 }, { 4080, 95 },
    { 4145, 100 },
};

static inline int battery_percent_from_curve(const int (*curve)[2], int n, double uv)
{
    double mv = uv / 1000.0;
    int i;

    if (mv <= curve[0][0])
        return 0;
    if (mv >= curve[n - 1][0])
        return 100;
    for (i = 1; i < n; i++) {
        if (mv <= curve[i][0]) {
            double lo = curve[i - 1][0], hi = curve[i][0];
            double plo = curve[i - 1][1], phi = curve[i][1];
            return (int)(plo + (phi - plo) * (mv - lo) / (hi - lo) + 0.5);
        }
    }
    return 100;
}

/* The shown value towards pct, a point a minute: faster than any use or
 * charge, slow enough that a corrected estimate never jumps. */
static inline void battery_estimate_move(struct battery_estimate *e, int pct, long long now_s)
{
    long long step = (now_s - e->moved_s) / 60;
    int diff = pct - e->shown;

    if (diff == 0) {
        e->moved_s = now_s;
        return;
    }
    if (step < 1)
        return;
    if (step < (diff < 0 ? -diff : diff))
        diff = diff < 0 ? (int)-step : (int)step;
    e->shown += diff;
    e->moved_s = now_s;
}

/* The generic curve. */
static inline int battery_percent_from_ocv(double uv)
{
    return battery_percent_from_curve(battery_ocv_curve,
        (int)(sizeof(battery_ocv_curve) / sizeof(battery_ocv_curve[0])), uv);
}

/*
 * Anbernic RG34XX SP, fitted on nine days of one console's log (Discord
 * TraceFractal, 2026-12-19/28: 21 runs on battery joined where their
 * voltages overlap, charge level = the remaining use, weighed as in
 * battery-learn.h). The first fit (one rundown that began below a full
 * charge) called 4.04 V full: 100 % for the first hour, 90 % shown at 82.
 */
static const int battery_curve_rg34xxsp[][2] = {
    { 3100, 0 }, { 3385, 5 }, { 3425, 10 }, { 3465, 15 }, { 3505, 20 },
    { 3525, 25 }, { 3540, 30 }, { 3555, 35 }, { 3580, 40 }, { 3605, 45 },
    { 3620, 50 }, { 3640, 55 }, { 3670, 60 }, { 3705, 65 }, { 3745, 70 },
    { 3800, 75 }, { 3860, 80 }, { 3920, 85 }, { 3985, 90 }, { 4035, 95 },
    { 4100, 100 },
};

/*
 * Anbernic RG40XX V (a V2 unit), fitted the same way on a community rundown
 * (Discord K1aus, 2026-12-19/21: from 4.12 V to the shutdown at ~3.07 V,
 * backlight 50; level = remaining time awake). Flatter than the CubeXX and
 * the SP: 3.80 V is half charge (the generic curve read ~38 %, the gauge
 * reached 0 % with ~10 % left). A second unit (2026-12-27, 125 min awake)
 * agrees from 86 to 60 %: 26 points for 862 mAh of 3200.
 */
static const int battery_curve_rg40xxv[][2] = {
    { 3100, 0 }, { 3366, 5 }, { 3418, 10 }, { 3472, 15 }, { 3527, 20 },
    { 3571, 25 }, { 3616, 30 }, { 3658, 35 }, { 3705, 40 }, { 3756, 45 },
    { 3796, 50 }, { 3824, 55 }, { 3851, 60 }, { 3883, 65 }, { 3926, 70 },
    { 3972, 75 }, { 3994, 80 }, { 4030, 85 }, { 4052, 90 }, { 4069, 95 },
    { 4101, 100 },
};

/*
 * Anbernic RG35XX H, fitted the same way on a community log (Discord
 * laysiege0_04072, 2026-12-29: from Full to the shutdown at 3.07 V, 7.8 h
 * awake, backlight 60). Two other runs of the same log, not used for it, agree
 * within 2 and 5 points. Until then the mean read up to 10 points low here.
 */
static const int battery_curve_rg35xxh[][2] = {
    { 3110, 0 }, { 3360, 5 }, { 3417, 10 }, { 3464, 15 }, { 3497, 20 },
    { 3532, 25 }, { 3553, 30 }, { 3571, 35 }, { 3587, 40 }, { 3605, 45 },
    { 3624, 50 }, { 3648, 55 }, { 3685, 60 }, { 3732, 65 }, { 3784, 70 },
    { 3839, 75 }, { 3885, 80 }, { 3943, 85 }, { 3993, 90 }, { 4050, 95 },
    { 4125, 100 },
};

#define BATTERY_CURVE(e, c) do { (e)->curve = (c); \
    (e)->curve_n = (int)(sizeof(c) / sizeof((c)[0])); } while (0)

/* The curve for a device-tree model string; the generic one for others. */
static inline void battery_curve_for_model(struct battery_estimate *e, const char *model)
{
    e->curve = NULL;
    e->curve_n = 0;
    if (!model)
        return;
    if (strstr(model, "CubeXX"))
        BATTERY_CURVE(e, battery_curve_cubexx);
    else if (strstr(model, "RG34XX-SP"))
        BATTERY_CURVE(e, battery_curve_rg34xxsp);
    else if (strstr(model, "RG40XX V"))
        BATTERY_CURVE(e, battery_curve_rg40xxv);
    else if (strstr(model, "RG35XX H"))
        BATTERY_CURVE(e, battery_curve_rg35xxh);
}

static inline int battery_estimate_percent(const struct battery_estimate *e, double uv)
{
    return e->curve ? battery_percent_from_curve(e->curve, e->curve_n, uv)
                    : battery_percent_from_ocv(uv);
}

/* What the voltage loses to this load average beyond the usual one. Four busy
 * cores are the most there is: more waiting programs draw no more. */
static inline double battery_load_uv(double load)
{
    return load < 0 ? 0 : BATTERY_LOAD_UV * ((load > 4 ? 4 : load) - BATTERY_LOAD_USUAL);
}

/* The load average of the next samples; < 0: unknown. */
static inline void battery_estimate_load(struct battery_estimate *e, double load)
{
    e->load_uv = battery_load_uv(load);
}

/*
 * One sample. voltage_uv <= 0: no reading (gauge_percent is returned, or -1).
 * current_ua: the charge current (only used while charging). now_s: a
 * monotonic clock in seconds.
 */
/*
 * With the charge limit on (the driver's charge_control_end_threshold
 * below 100), "Full" means the limit holds charging, even when the gauge
 * re-learned to 100 % meanwhile: the battery rests on the charger, it is
 * not full (nightly 3: the shown value jumped from the limit to 100 %).
 */
static inline enum battery_flow battery_flow_with_limit(enum battery_flow flow, int end_threshold)
{
    return flow == BATTERY_FULL && end_threshold < 100 ? BATTERY_IDLE : flow;
}

static inline int battery_estimate_update(struct battery_estimate *e,
                                          enum battery_flow flow,
                                          long voltage_uv, long current_ua,
                                          int gauge_percent, long long now_s)
{
    double ocv;
    int pct, gauge_before;
    bool was_charging, gap, resumed;
    long long prev_s;

    if (voltage_uv <= 0)
        return gauge_percent;
    /* "Full" is also what the AXP717 reports while the charge limit holds
     * charging (gauge at the limit): the system then runs from USB and the
     * cell rests, so its voltage is the open-circuit one. */
    if (flow == BATTERY_FULL && gauge_percent >= 0 && gauge_percent < 98)
        flow = BATTERY_IDLE;
    if (flow == BATTERY_FULL) {
        e->started = true;
        e->ocv_uv = 4200000.0;
        e->shown = 100;
        e->flow = flow;
        e->last_s = now_s;
        e->moved_s = now_s;
        e->gauge = gauge_percent;
        e->resumed = false;
        return 100;
    }

    if (flow == BATTERY_CHARGING && current_ua > 0)
        ocv = (double)voltage_uv - (double)current_ua * BATTERY_R_MOHM / 1000.0;
    else if (flow == BATTERY_CHARGING || flow == BATTERY_IDLE)
        ocv = (double)voltage_uv;
    else
        ocv = (double)voltage_uv + BATTERY_LOAD_COMP_UV + e->load_uv;

    was_charging = e->flow != BATTERY_DISCHARGING;
    gauge_before = e->gauge;
    resumed = e->resumed;
    gap = resumed || (e->started && now_s - e->last_s > BATTERY_GAP_S);
    prev_s = e->last_s;
    e->last_s = now_s;
    e->gauge = gauge_percent;
    e->resumed = false;
    if (!e->started) {
        e->started = true;
        e->ocv_uv = ocv;
        e->shown = battery_estimate_percent(e, ocv);
        e->flow = flow;
        e->hold_until_s = 0;
        e->settle_until_s = now_s + BATTERY_SETTLE_S;
        e->moved_s = now_s;
        return e->shown;
    }
    if (gap) {
        /* Slept, or a restart: one reading under an unknown load (the boot
         * itself is a heavy one) must not move the value, and on battery it
         * could never come back up. */
        bool charged;

        pct = battery_estimate_percent(e, ocv);
        charged = pct > e->shown && ((gauge_before >= 0 && gauge_percent > gauge_before + 1) ||
                                     pct > e->shown + BATTERY_FAR);
        e->ocv_uv = ocv;
        e->flow = flow;
        e->settle_until_s = now_s + BATTERY_SETTLE_S;
        e->hold_until_s = e->settle_until_s;
        e->moved_s = now_s;
        if (charged || pct < e->shown - BATTERY_FAR || pct < BATTERY_LOW) {
            e->hold_until_s = 0;
            e->shown = pct;
        }
        return e->shown;
    }
    if (flow != e->flow && (flow == BATTERY_DISCHARGING || e->flow == BATTERY_DISCHARGING)) {
        /* Onto or off the charger: another correction applies now, start
         * smoothing again from here. Charging <-> resting on the charger
         * (charge limit) both estimate the same open-circuit voltage: the
         * smoothing goes on (the first resting sample still carries the
         * charge current's rise). */
        e->ocv_uv = ocv;
        if (flow == BATTERY_DISCHARGING && was_charging)
            e->hold_until_s = now_s + BATTERY_UNPLUG_HOLD_S;
        e->flow = flow;
    } else if (now_s > prev_s) {
        /* Low-pass with a time constant of BATTERY_TAU_S, whatever the
         * sample rate (a minute timer plus the gauge's uevents). */
        double dt = (double)(now_s - prev_s);
        double tau = flow == BATTERY_DISCHARGING && now_s <= e->settle_until_s ? BATTERY_SETTLE_TAU_S : BATTERY_TAU_S;
        e->ocv_uv += dt / (dt + tau) * (ocv - e->ocv_uv);
    }
    e->flow = flow;

    pct = battery_estimate_percent(e, e->ocv_uv);
    if (flow == BATTERY_DISCHARGING) {
        if (pct < BATTERY_LOW && pct < e->shown)
            e->shown = pct;
        if (now_s < e->hold_until_s || pct > e->shown) {
            e->moved_s = now_s;
            return e->shown;
        }
        battery_estimate_move(e, pct, now_s);
    } else {
        /* On the charger, charging or resting (charge limit held: the
         * cell relaxes after the charge stops, a few points of voltage):
         * never lower, or the limit would start charging again. */
        battery_estimate_move(e, pct > e->shown ? pct : e->shown, now_s);
    }
    return e->shown;
}

/* Go on from the value given out before a restart (statusd's battery log);
 * gauge: the gauge then, -1 unknown. Before the first sample. */
static inline void battery_estimate_resume(struct battery_estimate *e, int shown, int gauge)
{
    if (e->started || shown < 0 || shown > 100)
        return;
    e->started = true;
    e->resumed = true;
    e->shown = shown;
    e->gauge = gauge;
}

/* The power_supply status line as a flow; end_threshold as above. */
static inline enum battery_flow battery_flow_from(const char *status, int end_threshold)
{
    if (!strcmp(status, "Charging"))
        return BATTERY_CHARGING;
    if (!strcmp(status, "Discharging"))
        return BATTERY_DISCHARGING;
    if (!strcmp(status, "Full"))
        return battery_flow_with_limit(BATTERY_FULL, end_threshold);
    return BATTERY_IDLE;
}

/*
 * The charge limit on the shown percentage (nightly 2, user decision
 * 2026-12-13). statusd shows a voltage-based percentage, the driver
 * (0102) stops and resumes charging on the gauge's: its threshold is
 * steered so the two meet. At or above the limit: the gauge's value now,
 * on the charger and on battery alike (the driver holds charging;
 * statusd's value does not fall while resting on the charger, so it stays
 * held until unplugged; on battery so that plugging in does not charge at
 * all: nightly 3, a limit lowered below the shown value still charged on
 * the next plug-in); below it: the gauge plus the distance still to go,
 * so a charge in sleep or power off (nobody steering) also ends near the
 * limit. Off (100) and without a shown or gauge value: the limit itself,
 * as before.
 */
static inline int charge_threshold_for(int limit, int shown, int gauge)
{
    int t;

    if (limit >= 100 || shown < 0 || gauge < 0)
        return limit;
    if (shown >= limit)
        t = gauge;
    else {
        t = gauge + (limit - shown);
        if (t <= gauge)
            t = gauge + 1;
    }
    /* 100 is "no limit" for the driver: a gauge re-learned to 100 % while
     * held would start charging again (nightly 3). */
    return t < 50 ? 50 : t > 99 ? 99 : t;
}

#endif
