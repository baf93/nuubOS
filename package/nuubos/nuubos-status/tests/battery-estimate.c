/*
 * Host test: the voltage-based battery percentage (src/battery-estimate.h).
 * Run: sh package/nuubos/nuubos-status/tests/battery-estimate.sh (HOST-1)
 */
#include <stdio.h>
#include <stdlib.h>
#include "../src/battery-estimate.h"

static int fails;
#define CHECK(what, cond) do { if (cond) printf("[PASS] %s\n", what); \
    else { printf("[FAIL] %s\n", what); fails++; } } while (0)

/* A rundown replayed, a sample a minute: run[] = loaded voltage, true %;
 * `pace` minutes between its points, linear in between. */
static void replay(const char *name, const char *model, const int (*run)[2], int n, int pace)
{
    struct battery_estimate m = { 0 };
    long long tm = 5000;
    int k, worst = 0, last = 101;
    bool monotonic = true;
    char what[96];

    battery_curve_for_model(&m, model);
    for (k = 0; k + 1 < n; k++) {
        int step;
        for (step = 0; step < pace; step++) {
            long mv = run[k][0] + (run[k + 1][0] - run[k][0]) * step / pace;
            int r = battery_estimate_update(&m, BATTERY_DISCHARGING, mv * 1000, 0, 50, tm += 60);
            double truth = run[k][1] + (run[k + 1][1] - run[k][1]) * step / (double)pace;
            int err = (int)(r - truth < 0 ? truth - r : r - truth);
            if (r > last)
                monotonic = false;
            last = r;
            /* the 10 min smoothing lags a falling voltage: skip the
             * first half hour */
            if (tm - 5000 > 1800 && err > worst)
                worst = err;
        }
    }
    snprintf(what, sizeof(what), "%s rundown replay never rises", name);
    CHECK(what, monotonic);
    printf("       (largest difference %d points)\n", worst);
    snprintf(what, sizeof(what), "%s rundown replay within 5 points", name);
    CHECK(what, worst <= 5);
}

int main(void)
{
    struct battery_estimate e = { 0 };
    int p, q, i;
    long long t = 1000;

    CHECK("curve ends", battery_percent_from_ocv(4250000) == 100 &&
          battery_percent_from_ocv(3000000) == 0);
    CHECK("unknown model: 3.61-3.80 V, half charge on the four fitted cells, is 40-68 %",
          battery_percent_from_ocv(3615000) >= 38 && battery_percent_from_ocv(3796000) <= 68);
    CHECK("no voltage: gauge value", battery_estimate_update(&e, BATTERY_DISCHARGING, -1, 0, 63, t) == 63);

    /* Per-model curves: the CubeXX one from its 2026-12-17 rundown
     * (loaded voltage at half charge 3.584 V, at 10 % 3.369 V); any other
     * model keeps the generic curve. */
    {
        struct battery_estimate m = { 0 };
        battery_curve_for_model(&m, "Anbernic RG35XX Plus");
        CHECK("other models: generic curve", m.curve == NULL);
        battery_curve_for_model(&m, "Anbernic RG34XX-SP");
        CHECK("RG34XX SP: its own curve", m.curve == battery_curve_rg34xxsp);
        battery_curve_for_model(&m, "Anbernic RG40XX V");
        CHECK("RG40XX V: its own curve", m.curve == battery_curve_rg40xxv);
        battery_curve_for_model(&m, "Anbernic RG35XX H");
        CHECK("RG35XX H: its own curve", m.curve == battery_curve_rg35xxh);
        battery_curve_for_model(&m, "Anbernic RG40XX H");
        CHECK("RG40XX H: generic curve", m.curve == NULL);
        battery_curve_for_model(&m, "Anbernic RG CubeXX ");
        CHECK("CubeXX: its own curve", m.curve != NULL);
        CHECK("CubeXX 3.584 V loaded = ~50 %",
              battery_estimate_update(&m, BATTERY_DISCHARGING, 3584000, 0, 40, t) == 50);
    }
    /* A second RG34XX SP (Discord mosthigh777, 2026-12-29), not used for the
     * curve: charge left, voltage read, load. Playing (load 4) it read up to
     * 8 points low before the load was counted. */
    {
        static const struct { int left, mv; double load; } run[] = {
            { 95, 4002, 0.3 }, { 90, 3940, 0.4 }, { 85, 3848, 4.1 }, { 75, 3752, 4.6 }, { 65, 3668, 3.8 },
            { 55, 3587, 4.1 }, { 50, 3566, 4.0 }, { 45, 3547, 3.8 }, { 40, 3520, 3.8 }, { 35, 3522, 0.9 },
            { 30, 3508, 0.1 }, { 25, 3452, 4.5 }, { 20, 3444, 3.9 }, { 15, 3404, 4.5 }, { 10, 3355, 4.8 },
        };
        size_t k;
        int worst = 0;

        for (k = 0; k < sizeof(run) / sizeof(run[0]); k++) {
            struct battery_estimate m = { 0 };
            int r;

            battery_curve_for_model(&m, "Anbernic RG34XX-SP");
            battery_estimate_load(&m, run[k].load);
            r = abs(battery_estimate_update(&m, BATTERY_DISCHARGING, run[k].mv * 1000L, 0, 50, t) - run[k].left);
            worst = r > worst ? r : worst;
        }
        printf("  another RG34XX SP: worst %d points\n", worst);
        CHECK("another RG34XX SP, playing and idle: within 5 points", worst <= 5);
    }
    /* The rundowns replayed, a sample a minute: loaded voltage, true %
     * (CubeXX 2026-12-17; RG34XX SP and RG40XX V community logs,
     * 2026-12-19/28). */
    {
        static const int cubexx[][2] = {
            { 4113, 100 }, { 3986, 90 }, { 3875, 80 }, { 3778, 70 }, { 3651, 60 },
            { 3584, 50 }, { 3540, 40 }, { 3500, 30 }, { 3453, 20 }, { 3369, 10 },
            { 3318, 5 },
        };
        static const int rg34xxsp[][2] = {
            { 4060, 100 }, { 3955, 90 }, { 3830, 80 }, { 3715, 70 }, { 3640, 60 },
            { 3590, 50 }, { 3550, 40 }, { 3510, 30 }, { 3475, 20 }, { 3395, 10 },
            { 3285, 0 },
        };
        static const int rg40xxv[][2] = {
            { 4057, 100 }, { 4022, 90 }, { 3965, 80 }, { 3896, 70 }, { 3821, 60 },
            { 3766, 50 }, { 3675, 40 }, { 3585, 30 }, { 3498, 20 }, { 3388, 10 },
            { 3230, 0 },
        };
        replay("CubeXX", "Anbernic RG CubeXX", cubexx, (int)(sizeof(cubexx) / sizeof(cubexx[0])), 39);
        replay("RG34XX SP", "Anbernic RG34XX-SP", rg34xxsp, (int)(sizeof(rg34xxsp) / sizeof(rg34xxsp[0])), 48);
        /* Discord laysiege0_04072, 2026-12-29 */
        static const int rg35xxh[][2] = {
            { 4095, 100 }, { 3963, 90 }, { 3855, 80 }, { 3754, 70 }, { 3655, 60 },
            { 3594, 50 }, { 3557, 40 }, { 3523, 30 }, { 3467, 20 }, { 3387, 10 },
            { 3165, 0 },
        };
        replay("RG35XX H", "Anbernic RG35XX H", rg35xxh, (int)(sizeof(rg35xxh) / sizeof(rg35xxh[0])), 47);
        replay("RG40XX V", "Anbernic RG40XX V", rg40xxv, (int)(sizeof(rg40xxv) / sizeof(rg40xxv[0])), 51);
    }

    /* The RG34XX SP report: 4.039 V on battery right after a charge that
     * ended at the 4.1 V cap, gauge 100 %: not 100. */
    p = battery_estimate_update(&e, BATTERY_DISCHARGING, 4039000, 0, 100, t);
    CHECK("4.04 V on battery is not 100 %", p >= 80 && p <= 97);

    /* On battery the shown value never rises (voltage recovers after load). */
    for (i = 0; i < 10; i++)
        q = battery_estimate_update(&e, BATTERY_DISCHARGING, 4100000, 0, 100, t += 60);
    CHECK("no rise on battery", q == p);
    for (i = 0; i < 60; i++)
        q = battery_estimate_update(&e, BATTERY_DISCHARGING, 3800000, 0, 70, t += 60);
    CHECK("falls with the voltage", q < p && q >= 63 && q <= 75);

    /* A one-sample sag (a heavy frame) moves it a little, not to the sag. */
    p = q;
    q = battery_estimate_update(&e, BATTERY_DISCHARGING, 3600000, 0, 70, t += 60);
    CHECK("sag is smoothed", p - q <= 4);

    /* On the charger: I*R is taken off and the value never falls. */
    {
        struct battery_estimate c = { 0 };
        int r = battery_estimate_update(&c, BATTERY_CHARGING, 3950000, 1500000, 50, t);
        CHECK("charging: 3.95 V at 1.5 A is ~3.83 V", r >= 65 && r <= 75);
    }
    p = battery_estimate_update(&e, BATTERY_CHARGING, 3950000, 1500000, 50, t += 5);
    CHECK("plugging in never lowers it", p >= q);
    q = battery_estimate_update(&e, BATTERY_CHARGING, 3900000, 1500000, 50, t += 60);
    CHECK("no fall while charging", q >= p);

    /* Unplugged: held a few minutes, then free to fall again. */
    p = battery_estimate_update(&e, BATTERY_DISCHARGING, 3600000, 0, 50, t += 5);
    CHECK("held right after unplugging", p == q);
    for (i = 0; i < 10; i++)
        p = battery_estimate_update(&e, BATTERY_DISCHARGING, 3600000, 0, 50, t += 60);
    CHECK("falls after the hold", p < q);

    /* Charge limit holding: "Full" with the gauge at the limit is the rested
     * voltage (CubeXX: gauge 79, 3.951 V); a real end of charge is 100. */
    for (i = 0; i < 60; i++)
        p = battery_estimate_update(&e, BATTERY_FULL, 3951000, 394000, 79, t += 60);
    CHECK("Full at the charge limit uses the voltage", p >= 78 && p <= 88);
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

    /* A short sleep under another load: the value goes on, no jump, and
     * follows once the cell has settled. */
    {
        struct battery_estimate c = { 0 };
        int before, r = 0;

        t = 100000;
        for (i = 0; i < 40; i++)
            before = battery_estimate_update(&c, BATTERY_DISCHARGING, 3650000, 0, 50, t += 60);
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3590000, 0, 50, t += 1800);
        CHECK("wake under a heavier load: no jump", r == before);
        for (i = 0; i < 10; i++)
            r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3650000, 0, 50, t += 60);
        CHECK("and at most two points after it", r >= before - 2);
        before = r;
        /* Charged while asleep, unplugged before the wake. */
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3790000, 0, 62, t += 3600);
        CHECK("charged asleep: the value rises", r > before + 5);
        before = r;
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3850000, 0, 62, t += 3600);
        CHECK("recovered at rest, gauge still: no rise", r == before);
    }
    /* A restart (statusd, a boot) goes on from the logged value. */
    {
        struct battery_estimate c = { 0 };
        int r;

        battery_estimate_resume(&c, 56, 40);
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3610000, 0, 40, 20);
        CHECK("boot load: the value before the restart stands", r == 56);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, 56, 40);
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3950000, 0, 90, 20);
        CHECK("charged while off: the new level", r >= 80);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, 80, 70);
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3500000, 0, 20, 20);
        CHECK("drained while off: the new level", r < 25);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, 14, 5);
        r = battery_estimate_update(&c, BATTERY_DISCHARGING, 3250000, 0, 1, 20);
        CHECK("near empty nothing is held", r < 10);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, 50, 30);
        r = battery_estimate_update(&c, BATTERY_CHARGING, 3990000, 2000000, 35, 20);
        CHECK("restarted on the charger after a charge: the new level", r > 60);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, 60, 30);
        r = battery_estimate_update(&c, BATTERY_CHARGING, 3990000, 2000000, 30, 20);
        for (i = 0, q = r; i < 20; i++) {
            p = battery_estimate_update(&c, BATTERY_CHARGING, 3990000, 2000000, 30, 80 + 60 * i);
            if (p > q + 1)
                break;
            q = p;
        }
        CHECK("a corrected value moves a point a minute", i == 20 && q > 65);
        memset(&c, 0, sizeof(c));
        battery_estimate_resume(&c, -1, -1);
        CHECK("no log: from the voltage", battery_estimate_update(&c, BATTERY_DISCHARGING, 3650000, 0, 50, 20) ==
              battery_percent_from_ocv(3680000));
    }

    return fails ? 1 : 0;
}
