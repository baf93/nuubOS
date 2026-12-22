/* Host test of src/battery-learn.h: synthetic rundowns of a cell whose
 * true curve is the model's minus 40 mV. Run: sh tests/battery-learn.sh */
#include "../src/battery-learn.h"
#include <assert.h>

static const int model[LEARN_POINTS] = { 3120, 3350, 3400, 3450, 3485, 3510, 3530, 3555, 3570, 3590,
    3615, 3640, 3680, 3745, 3810, 3845, 3905, 3960, 4015, 4080, 4145 };
static char logbuf[1 << 20];
static int fails;

#define CHECK(c, m) do { if (!(c)) { printf("[FAIL] %s\n", m); fails++; } } while (0)

/* A rundown from 100 % to `to` % at `ma`, one sample a minute, then
 * `tail` (a new boot, a charger line, or nothing). */
static void rundown(int ma, int to, const char *tail, int shift_mv)
{
    size_t o = 0;
    long long boot = 100;
    double pct;
    int minute = 0;

    o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "# nuubOS battery log: header\n");
    o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "2026-12-20T08:00:00,50,Charging,90,90,4100,1200,1,1000,80,0.1\n");
    for (pct = 100; pct >= to; pct -= 100.0 / 360.0) { /* 6 h */
        int k = (int)(pct / 5), mv;
        double f = pct / 5 - k;

        mv = k >= 20 ? model[20] : (int)(model[k] + f * (model[k + 1] - model[k]));
        mv += shift_mv - 30; /* the log holds the loaded voltage */
        o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "2026-12-20T%02d:%02d:00,%lld,Discharging,50,50,%d,%d,0,1000,80,1.0\n",
            9 + minute / 60, minute % 60, boot, mv, ma);
        boot += 60;
        minute++;
    }
    o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "%s", tail);
}

static void fresh(struct learn_state *st)
{
    memset(st, 0, sizeof(*st));
    memcpy(st->curve, model, sizeof(model));
}

int main(int argc, char **argv)
{
    struct learn_state st, st2;
    char text[512];
    int k, moved = 0;

    if (argc > 1) {
        /* A real log: what it would teach the CubeXX curve. */
        FILE *f = fopen(argv[1], "r");
        size_t got = f ? fread(logbuf, 1, sizeof(logbuf) - 1, f) : 0;

        if (f)
            fclose(f);
        logbuf[got] = '\0';
        fresh(&st);
        printf("learned=%d\n", battery_learn(logbuf, model, &st));
        for (k = 0; k < LEARN_POINTS; k++)
            printf("%d%%:%d(%+d) ", k * 5, st.curve[k], st.curve[k] - model[k]);
        printf("\n");
        return 0;
    }
    /* A complete run (log ends on battery): learns 30 % of -40 mV. */
    fresh(&st);
    rundown(400, 0, "", -40);
    CHECK(battery_learn(logbuf, model, &st) == 1, "complete run learned");
    for (k = 2; k <= 19; k++)
        if (st.curve[k] - model[k] <= -4 && st.curve[k] - model[k] >= -16)
            moved++;
    CHECK(moved >= 14, "points moved ~12 mV towards the cell");
    CHECK(st.runs == 1, "one run counted");
    /* The same run again: nothing. */
    st2 = st;
    CHECK(battery_learn(logbuf, model, &st2) == 0 && !memcmp(&st, &st2, sizeof(st)), "a run is learned once");
    /* Ended by a new boot: complete too. */
    fresh(&st);
    rundown(400, 0, "2026-12-20T16:00:00,20,Charging,5,5,3700,1500,1,1000,80,0.1\n", -40);
    CHECK(battery_learn(logbuf, model, &st) == 1, "run ended by a shutdown and a new boot");
    /* A reboot on battery halfway (a deploy): still one run. */
    {
        char *mid = strstr(logbuf, "T12:00:00,");
        if (mid) {
            char *b = strchr(mid, ',') + 1;
            memcpy(b, "00007", 5); /* boot_s restarts below the previous value */
        }
    }
    fresh(&st);
    CHECK(battery_learn(logbuf, model, &st) == 1, "reboot on battery inside a run");
    /* Ended by the charger in the same boot: not complete. */
    fresh(&st);
    rundown(400, 0, "2026-12-20T15:10:00,30000,Charging,5,5,3700,1500,1,1000,80,0.1\n", -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "plugged in before empty: nothing");
    /* Not down to 10 %: nothing. */
    fresh(&st);
    rundown(400, 40, "", -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "half a run: nothing");
    /* No discharge current: nothing. */
    fresh(&st);
    rundown(0, 0, "", -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "no current reading: nothing");
    /* Far off: bounded at 80 mV after many runs. */
    fresh(&st);
    for (k = 0; k < 30; k++) {
        rundown(400, 0, "", -300);
        st.last_run[0] = '\0';
        battery_learn(logbuf, model, &st);
    }
    for (k = 0, moved = 0; k < LEARN_POINTS; k++)
        if (model[k] - st.curve[k] > LEARN_BOUND_MV)
            moved++;
    CHECK(moved == 0, "bounded around the model");
    for (k = 1; k < LEARN_POINTS; k++)
        CHECK(st.curve[k] > st.curve[k - 1], "curve rising");
    /* Round trip of the state file; another model is ignored. */
    battery_learn_format(&st, "Anbernic RG CubeXX", text, sizeof(text));
    CHECK(battery_learn_parse(text, "Anbernic RG CubeXX", &st2) && !memcmp(st.curve, st2.curve, sizeof(st.curve)), "state round trip");
    CHECK(!battery_learn_parse(text, "Anbernic RG40XX V", &st2), "other model ignored");
    if (!fails)
        printf("[PASS] battery learning\n");
    return fails != 0;
}
