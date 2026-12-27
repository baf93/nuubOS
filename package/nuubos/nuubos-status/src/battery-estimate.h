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
 *     handheld load (~0.35 A) is assumed, V + 30 mV.
 * R ~ 0.08 ohm: an RG34XX SP report (4.186 V charging at 1.486 A, 4.039 V
 * right after unplugging under ~0.35 A: 147 mV over 1.84 A) and the CubeXX
 * (3.96 V at 1.98 A, 3.81 V a few seconds after the charge stopped, some
 * of it relaxation). The open-circuit voltage goes through a
 * typical 4.2 V lithium-ion curve, smoothed over ~10 minutes; the shown value never rises on
 * battery and never falls on the charger (charging or resting there), and is
 * held for a few minutes
 * after unplugging while the cell relaxes. "Full" at the end of a charge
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
#define BATTERY_UNPLUG_HOLD_S 180
/* Longer than this without a sample (sleep): start from the new reading. */
#define BATTERY_GAP_S 600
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
    /* the model's curve (battery_curve_for_model); NULL: the generic one */
    const int (*curve)[2];
    int curve_n;
};

/* Typical lithium-ion (4.2 V) open-circuit curve, mV -> %. */
static const int battery_ocv_curve[][2] = {
    { 3270, 0 }, { 3610, 5 }, { 3690, 10 }, { 3710, 15 }, { 3730, 20 },
    { 3750, 25 }, { 3770, 30 }, { 3790, 35 }, { 3800, 40 }, { 3820, 45 },
    { 3840, 50 }, { 3850, 55 }, { 3870, 60 }, { 3910, 65 }, { 3950, 70 },
    { 3980, 75 }, { 4020, 80 }, { 4080, 85 }, { 4110, 90 }, { 4150, 95 },
    { 4200, 100 },
};

/*
 * Anbernic RG CubeXX, fitted on a full rundown (2026-12-17: 100 % to the
 * shutdown in 6 h 32 min, backlight 80, video + busy cores, ~constant load;
 * charge level = remaining time on battery). Its values are the open-circuit
 * estimate this code makes on battery (loaded voltage + 30 mV). The cell
 * spends the whole second half of its charge between 3.61 and 3.12 V, where
 * the generic curve read 0-5 % (50 % shown as 6 %). One load only: refit
 * with more rundowns (battery log, docs/dev/platform.md).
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

/* The generic curve. */
static inline int battery_percent_from_ocv(double uv)
{
    return battery_percent_from_curve(battery_ocv_curve,
        (int)(sizeof(battery_ocv_curve) / sizeof(battery_ocv_curve[0])), uv);
}

/*
 * Anbernic RG34XX SP, fitted on a community rundown (Beacon nightly 3,
 * Discord TraceFractal, 2026-12-19/20: 3364 mAh counted awake from 4.04 V
 * to the shutdown at ~3.04 V, backlight 20, ~0.4 A; charge level = the
 * remaining counted mAh, sleeps left out). Same shape as the CubeXX: half
 * the charge sits below 3.61 V, where the generic curve read ~5 % and the
 * gauge 14 %. Open-circuit values as above (loaded + 30 mV).
 */
static const int battery_curve_rg34xxsp[][2] = {
    { 3100, 0 }, { 3377, 5 }, { 3416, 10 }, { 3460, 15 }, { 3496, 20 },
    { 3520, 25 }, { 3537, 30 }, { 3548, 35 }, { 3565, 40 }, { 3589, 45 },
    { 3608, 50 }, { 3621, 55 }, { 3642, 60 }, { 3670, 65 }, { 3704, 70 },
    { 3739, 75 }, { 3802, 80 }, { 3848, 85 }, { 3886, 90 }, { 3949, 95 },
    { 4037, 100 },
};

/*
 * Anbernic RG40XX V (a V2 unit), fitted the same way on a community rundown
 * (Discord K1aus, 2026-12-19/21: 3660 mAh counted awake from 4.12 V to the
 * shutdown at ~3.07 V, backlight 50, ~0.43 A). Flatter than the CubeXX and
 * the SP: 3.80 V is half charge (the generic curve read ~38 %, the gauge
 * reached 0 % with ~10 % left).
 */
static const int battery_curve_rg40xxv[][2] = {
    { 3100, 0 }, { 3366, 5 }, { 3418, 10 }, { 3472, 15 }, { 3527, 20 },
    { 3571, 25 }, { 3616, 30 }, { 3658, 35 }, { 3705, 40 }, { 3756, 45 },
    { 3796, 50 }, { 3824, 55 }, { 3851, 60 }, { 3883, 65 }, { 3926, 70 },
    { 3972, 75 }, { 3994, 80 }, { 4030, 85 }, { 4052, 90 }, { 4069, 95 },
    { 4101, 100 },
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
}

static inline int battery_estimate_percent(const struct battery_estimate *e, double uv)
{
    return e->curve ? battery_percent_from_curve(e->curve, e->curve_n, uv)
                    : battery_percent_from_ocv(uv);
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
    int pct;
    bool was_charging;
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
        return 100;
    }

    if (flow == BATTERY_CHARGING && current_ua > 0)
        ocv = (double)voltage_uv - (double)current_ua * BATTERY_R_MOHM / 1000.0;
    else if (flow == BATTERY_CHARGING || flow == BATTERY_IDLE)
        ocv = (double)voltage_uv;
    else
        ocv = (double)voltage_uv + BATTERY_LOAD_COMP_UV;

    was_charging = e->flow != BATTERY_DISCHARGING;
    if (e->started && now_s - e->last_s > BATTERY_GAP_S && flow == e->flow)
        e->ocv_uv = ocv;
    prev_s = e->last_s;
    e->last_s = now_s;
    if (!e->started) {
        e->started = true;
        e->ocv_uv = ocv;
        e->shown = battery_estimate_percent(e, ocv);
        e->flow = flow;
        e->hold_until_s = 0;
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
        e->ocv_uv += dt / (dt + BATTERY_TAU_S) * (ocv - e->ocv_uv);
    }
    e->flow = flow;

    pct = battery_estimate_percent(e, e->ocv_uv);
    if (flow == BATTERY_DISCHARGING) {
        if (now_s < e->hold_until_s)
            return e->shown;
        if (pct < e->shown)
            e->shown = pct;
    } else {
        /* On the charger, charging or resting (charge limit held: the
         * cell relaxes after the charge stops, a few points of voltage):
         * never lower, or the limit would start charging again. */
        if (pct > e->shown)
            e->shown = pct;
    }
    return e->shown;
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
