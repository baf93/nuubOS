/*
 * Host test: the voltage-based battery percentage (src/battery-estimate.h).
 * Run: sh package/nuubos/nuubos-status/tests/battery-estimate.sh (HOST-1)
 */
#include <stdio.h>
#include "../src/battery-estimate.h"

static int fails;
#define CHECK(what, cond) do { if (cond) printf("[PASS] %s\n", what); \
    else { printf("[FAIL] %s\n", what); fails++; } } while (0)

int main(void)
{
    struct battery_estimate e = { 0 };
    int p, q, i;
    long long t = 1000;

    CHECK("curve ends", battery_percent_from_ocv(4250000) == 100 &&
          battery_percent_from_ocv(3000000) == 0);
    CHECK("curve 3.84 V = 50 %", battery_percent_from_ocv(3840000) == 50);
    CHECK("no voltage: gauge value", battery_estimate_update(&e, BATTERY_DISCHARGING, -1, 0, 63, t) == 63);

    /* The RG34XX SP report: 4.039 V on battery right after a charge that
     * ended at the 4.1 V cap, gauge 100 %: not 100. */
    p = battery_estimate_update(&e, BATTERY_DISCHARGING, 4039000, 0, 100, t);
    CHECK("4.04 V on battery is not 100 %", p >= 80 && p <= 90);

    /* On battery the shown value never rises (voltage recovers after load). */
    for (i = 0; i < 10; i++)
        q = battery_estimate_update(&e, BATTERY_DISCHARGING, 4100000, 0, 100, t += 60);
    CHECK("no rise on battery", q == p);
    for (i = 0; i < 60; i++)
        q = battery_estimate_update(&e, BATTERY_DISCHARGING, 3800000, 0, 70, t += 60);
    CHECK("falls with the voltage", q < p && q >= 40 && q <= 50);

    /* A one-sample sag (a heavy frame) moves it a little, not to the sag. */
    p = q;
    q = battery_estimate_update(&e, BATTERY_DISCHARGING, 3600000, 0, 70, t += 60);
    CHECK("sag is smoothed", p - q <= 12);

    /* On the charger: I*R is taken off and the value never falls. */
    {
        struct battery_estimate c = { 0 };
        int r = battery_estimate_update(&c, BATTERY_CHARGING, 3950000, 1500000, 50, t);
        CHECK("charging: 3.95 V at 1.5 A is ~3.83 V", r >= 42 && r <= 50);
    }
    p = battery_estimate_update(&e, BATTERY_CHARGING, 3950000, 1500000, 50, t += 5);
    CHECK("plugging in never lowers it", p >= q);
    q = battery_estimate_update(&e, BATTERY_CHARGING, 3900000, 1500000, 50, t += 60);
    CHECK("no fall while charging", q >= p);

    /* Unplugged: held a few minutes, then free to fall again. */
    p = battery_estimate_update(&e, BATTERY_DISCHARGING, 3700000, 0, 50, t += 5);
    CHECK("held right after unplugging", p == q);
    for (i = 0; i < 10; i++)
        p = battery_estimate_update(&e, BATTERY_DISCHARGING, 3700000, 0, 50, t += 60);
    CHECK("falls after the hold", p < q);

    /* Charge limit holding: "Full" with the gauge at the limit is the rested
     * voltage (CubeXX: gauge 79, 3.951 V); a real end of charge is 100. */
    p = battery_estimate_update(&e, BATTERY_FULL, 3951000, 394000, 79, t += 60);
    CHECK("Full at the charge limit uses the voltage", p >= 65 && p <= 75);
    /* The charge stops (limit): the first resting sample still has the
     * charging rise; it must not jump the value (CubeXX 2026-12-13: 26 ->
     * 72 % stuck). */
    {
        struct battery_estimate c = { 0 };
        int r0 = battery_estimate_update(&c, BATTERY_CHARGING, 3960000, 1980000, 59, t);
        int r1 = battery_estimate_update(&c, BATTERY_IDLE, 3960000, 400000, 59, t + 20);
        CHECK("charging -> resting: no jump from the leftover rise", r1 - r0 <= 2);
    }
    /* Held there the cell relaxes: the value does not fall (else the
     * charge limit would start charging again). */
    for (i = 0; i < 20; i++)
        q = battery_estimate_update(&e, BATTERY_FULL, 3900000, 394000, 79, t += 60);
    CHECK("resting on the charger never lowers it", q == p);
    /* The gauge re-learns to 100 while the limit (80) holds: still the
     * resting voltage, no jump to 100 (nightly 3, 0.3 a). */
    CHECK("Full under a limit rests", battery_flow_with_limit(BATTERY_FULL, 80) == BATTERY_IDLE);
    CHECK("Full without a limit stays Full", battery_flow_with_limit(BATTERY_FULL, 100) == BATTERY_FULL);
    CHECK("charging under a limit unchanged", battery_flow_with_limit(BATTERY_CHARGING, 80) == BATTERY_CHARGING);
    p = battery_estimate_update(&e, battery_flow_with_limit(BATTERY_FULL, 80), 3920000, 0, 100, t += 60);
    CHECK("gauge at 100 under the limit: no jump to 100", p == q);
    p = battery_estimate_update(&e, BATTERY_FULL, 4180000, 0, 100, t += 60);
    CHECK("Full at the end of a charge is 100", p == 100);

    /* After a long sleep the new reading counts at once, not smoothed. */
    battery_estimate_update(&e, BATTERY_DISCHARGING, 4000000, 0, 90, t += 600);
    for (i = 0; i < 10; i++)
        battery_estimate_update(&e, BATTERY_DISCHARGING, 4000000, 0, 90, t += 60);
    p = battery_estimate_update(&e, BATTERY_DISCHARGING, 3750000, 0, 60, t += 8 * 3600);
    CHECK("after sleep: the new level at once", p <= battery_percent_from_ocv(3750000 + BATTERY_LOAD_COMP_UV));

    return fails ? 1 : 0;
}
