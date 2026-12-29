/* Host test of src/battery-learn.h: synthetic rundowns of a cell whose
 * true curve is the model's minus 40 mV. Run: sh tests/battery-learn.sh */
#include "../src/battery-learn.h"
#include <assert.h>

static const int model[LEARN_POINTS] = { 3120, 3350, 3400, 3450, 3485, 3510, 3530, 3555, 3570, 3590,
    3615, 3640, 3680, 3745, 3810, 3845, 3905, 3960, 4015, 4080, 4145 };
static char logbuf[1 << 20];
static int fails;

#define CHECK(c, m) do { if (!(c)) { printf("[FAIL] %s\n", m); fails++; } } while (0)

#define CHARGED "2026-12-20T20:00:00,20,Charging,5,5,3700,1500,1,1000,80,0.1\n"

/* A rundown from `from` % to `to` %, one sample a minute; the console
 * plays (backlight 80, load 2.7) above `idle_below` % and idles in Home
 * under it, where the same charge lasts longer. Then `tail`. */
static void rundown_mixed(int from, int to, int idle_below, const char *tail, int shift_mv)
{
    size_t o = 0;
    long long boot = 100;
    double pct = from;
    int minute = 0;

    o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "# nuubOS battery log: header\n");
    o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "2026-12-20T00:00:00,50,Charging,90,90,4100,1200,1,1000,80,0.1\n");
    while (pct >= to) {
        int k = (int)(pct / 5), mv, idle = pct < idle_below;
        double f = pct / 5 - k;

        mv = k >= 20 ? model[20] : (int)(model[k] + f * (model[k + 1] - model[k]));
        mv += shift_mv - 30; /* the log holds the loaded voltage */
        mv -= (int)(battery_load_uv(idle ? 0.0 : 2.7) / 1000);
        /* the current reads the same whatever the load (AXP717) */
        o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o, "2026-12-20T%02d:%02d:00,%lld,Discharging,50,50,%d,390,0,1000,%s\n",
            1 + minute / 60, minute % 60, boot, mv, idle ? "0,0.0" : "80,2.7");
        boot += 60;
        minute++;
        pct -= idle ? 100.0 / 360.0 / learn_use(80, 2.7) : 100.0 / 360.0;
    }
    snprintf(logbuf + o, sizeof(logbuf) - o, "%s", tail);
}

static void rundown(int from, int to, const char *tail, int shift_mv)
{
    rundown_mixed(from, to, 0, tail, shift_mv);
}

/* `add` mV on every sample from the time `from` on. */
static void raise_from(const char *from, int add, long long later_s)
{
    static char out[sizeof(logbuf)];
    size_t o = 0;
    char *p, *e;
    int on = 0;

    for (p = logbuf; *p; p = e) {
        char t[24], st[24], rest[64];
        long long b;
        int g, sh, mv;

        e = strchr(p, '\n') + 1;
        if (!strncmp(p, from, strlen(from)))
            on = 1;
        if (on && strstr(p, "Discharging") == strchr(strchr(p, ',') + 1, ',') + 1 &&
            sscanf(p, "%23[^,],%lld,%23[^,],%d,%d,%d,%63[^\n]", t, &b, st, &g, &sh, &mv, rest) == 7)
            o += (size_t)snprintf(out + o, sizeof(out) - o, "%s,%lld,%s,%d,%d,%d,%s\n", t, b + later_s, st, g, sh, mv + add, rest);
        else
            o += (size_t)snprintf(out + o, sizeof(out) - o, "%.*s", (int)(e - p), p);
    }
    memcpy(logbuf, out, o + 1);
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
    /* A complete run, charged afterwards: learns 30 % of -40 mV. */
    fresh(&st);
    rundown(100, 0, CHARGED, -40);
    CHECK(battery_learn(logbuf, model, &st) == 1, "complete run learned");
    for (k = 2; k <= 19; k++)
        if (st.curve[k] - model[k] <= -4 && st.curve[k] - model[k] >= -16)
            moved++;
    CHECK(moved >= 14, "points moved ~12 mV towards the cell");
    CHECK(st.runs == 1, "one run counted");
    /* The same run again: nothing. */
    st2 = st;
    CHECK(battery_learn(logbuf, model, &st2) == 0 && !memcmp(&st, &st2, sizeof(st)), "a run is learned once");
    /* The rotation cut the run's start off: still the same run. */
    st2 = st;
    {
        char *mid = strstr(logbuf, "2026-12-20T01:10:00");
        CHECK(mid && battery_learn(mid, model, &st2) == 0, "a run whose start the rotation cut is not learned again");
    }
    /* The log ends on battery at 6 %: a restart, not an empty battery. */
    fresh(&st);
    rundown(100, 6, "", -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "a run that is still going on: nothing yet");
    /* Half in a game, half idle in Home: the same curve, not a bent one
     * (the current reads the same in both). */
    fresh(&st);
    rundown_mixed(100, 0, 50, CHARGED, 0);
    CHECK(battery_learn(logbuf, model, &st) == 1, "mixed use learned");
    for (k = 1, moved = 0; k < 20; k++)
        if (abs(st.curve[k] - model[k]) > 4)
            moved++;
    CHECK(moved == 0, "mixed use does not bend the curve");
    /* A charge limit of 80 %. */
    fresh(&st);
    rundown(78, 0, CHARGED, -30);
    CHECK(battery_learn(logbuf, model, &st) == 1, "learns with a charge limit of 80 %");
    CHECK(st.curve[19] == model[19] && st.curve[10] < model[10], "and only where it has data");
    fresh(&st);
    rundown(70, 0, CHARGED, -30);
    CHECK(battery_learn(logbuf, model, &st) == 0, "started at 70 %: nothing");
    /* A short unfit run after the rundown does not hide it. */
    fresh(&st);
    rundown(100, 0, CHARGED, -40);
    {
        size_t o = strlen(logbuf);
        for (k = 0; k < 200; k++)
            o += (size_t)snprintf(logbuf + o, sizeof(logbuf) - o,
                "2026-12-21T%02d:%02d:00,%d,Discharging,50,50,%d,390,0,1000,0,0.1\n", k / 60, k % 60, 1000 + 60 * k, 3900 - k);
        snprintf(logbuf + o, sizeof(logbuf) - o, "2026-12-21T09:00:00,20,Charging,50,50,3900,1500,1,1000,80,0.1\n");
    }
    CHECK(battery_learn(logbuf, model, &st) == 1, "a rundown before an ordinary day is found");
    CHECK(battery_learn(logbuf, model, &st) == 0, "once");
    /* Charged while asleep in the same boot, no sample on the charger. */
    fresh(&st);
    rundown(100, 0, CHARGED, 0);
    raise_from("2026-12-20T03:00:00", 150, 7200);
    CHECK(battery_learn(logbuf, model, &st) == 0, "charged while asleep: nothing");
    /* A sleep that took a lot of the charge. */
    fresh(&st);
    rundown(100, 0, CHARGED, 0);
    raise_from("2026-12-20T02:00:00", -110, 36000);
    CHECK(battery_learn(logbuf, model, &st) == 0, "a long drain asleep: nothing");
    fresh(&st);
    rundown(100, 0, CHARGED, -40);
    /* A reboot on battery halfway (a deploy): still one run. */
    {
        char *mid = strstr(logbuf, "T04:00:00,");
        if (mid) {
            char *b = strchr(mid, ',') + 1;
            memcpy(b, "007", 3); /* boot_s restarts below the previous value */
        }
    }
    fresh(&st);
    CHECK(battery_learn(logbuf, model, &st) == 1, "reboot on battery inside a run");
    /* Ended by the charger in the same boot: not complete. */
    fresh(&st);
    rundown(100, 0, "2026-12-20T15:10:00,30000,Charging,5,5,3700,1500,1,1000,80,0.1\n", -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "plugged in before empty: nothing");
    /* Not down to 10 %: nothing. */
    fresh(&st);
    rundown(100, 40, CHARGED, -40);
    CHECK(battery_learn(logbuf, model, &st) == 0, "half a run: nothing");
    /* Far off: something is wrong with the run, not with the cell. */
    fresh(&st);
    rundown(100, 0, CHARGED, -300);
    CHECK(battery_learn(logbuf, model, &st) == 0, "a run far off is dropped");
    /* Bounded at 80 mV after many runs. */
    fresh(&st);
    for (k = 0; k < 60; k++) {
        rundown(100, 0, CHARGED, k < 20 ? -40 : k < 40 ? -80 : -110);
        st.last_run[0] = '\0';
        battery_learn(logbuf, model, &st);
    }
    CHECK(model[10] - st.curve[10] >= 70, "many runs do move it");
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
