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
};

/* Typical lithium-ion (4.2 V) open-circuit curve, mV -> %. */
static const int battery_ocv_curve[][2] = {
    { 3270, 0 }, { 3610, 5 }, { 3690, 10 }, { 3710, 15 }, { 3730, 20 },
    { 3750, 25 }, { 3770, 30 }, { 3790, 35 }, { 3800, 40 }, { 3820, 45 },
    { 3840, 50 }, { 3850, 55 }, { 3870, 60 }, { 3910, 65 }, { 3950, 70 },
    { 3980, 75 }, { 4020, 80 }, { 4080, 85 }, { 4110, 90 }, { 4150, 95 },
    { 4200, 100 },
};

static inline int battery_percent_from_ocv(double uv)
{
    const int n = (int)(sizeof(battery_ocv_curve) / sizeof(battery_ocv_curve[0]));
    double mv = uv / 1000.0;
    int i;

    if (mv <= battery_ocv_curve[0][0])
        return 0;
    if (mv >= battery_ocv_curve[n - 1][0])
        return 100;
    for (i = 1; i < n; i++) {
        if (mv <= battery_ocv_curve[i][0]) {
            double lo = battery_ocv_curve[i - 1][0], hi = battery_ocv_curve[i][0];
            double plo = battery_ocv_curve[i - 1][1], phi = battery_ocv_curve[i][1];
            return (int)(plo + (phi - plo) * (mv - lo) / (hi - lo) + 0.5);
        }
    }
    return 100;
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
        e->shown = battery_percent_from_ocv(ocv);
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

    pct = battery_percent_from_ocv(e->ocv_uv);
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

#endif
