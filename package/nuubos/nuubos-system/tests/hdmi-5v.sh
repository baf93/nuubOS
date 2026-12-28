#!/bin/sh
# Host test: systemd gives the HDMI pin its 5 V by itself for a TV whose list
# of modes cannot be read on battery (1024x768 without sound, Reddit report
# 2026-12-25), and only for that.
# Run: sh package/nuubos/nuubos-system/tests/hdmi-5v.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
F="$HERE/../src/systemd.c"
{
    cat <<EOC
#include <fcntl.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define HDMI_DIR "$T/tv"
#define nuubos_hdmi(name) HDMI_DIR "/" name
enum { IDLE_ACTIVE, IDLE_SLEEPING };
struct { int x; } unused;
struct runtime_state { struct { bool hdmi_5v; } cfg; bool hdmi_mute; long long hdmi_look_ms; char battery_state[32]; int idle_stage; };
static int read_text_file(const char *p, char *b, size_t n)
{
    int fd = open(p, O_RDONLY);
    ssize_t r = fd < 0 ? -1 : read(fd, b, n - 1);
    if (fd >= 0) close(fd);
    if (r < 0) return -1;
    b[r] = 0;
    return 0;
}
EOC
    for f in 'bool hdmi_read_nothing(' 'void hdmi_look(' 'bool hdmi_5v_wanted('; do sed -n "/^static $f/,/^}\$/p" "$F"; done
    cat <<'EOC'
static int fails;
static void put(const char *f, const char *v) { char p[512]; snprintf(p, sizeof p, HDMI_DIR "/%s", f); FILE *o = fopen(p, "w"); fputs(v, o); fclose(o); }
static void t(const char *what, struct runtime_state *st, const char *tv, const char *edid, const char *battery, bool want)
{
    put("status", tv); put("edid", edid);
    strcpy(st->battery_state, battery);
    hdmi_look(st);
    bool got = hdmi_5v_wanted(st);
    printf("[%s] %s\n", got == want ? "PASS" : "FAIL", what);
    fails += got != want;
}
int main(void)
{
    struct runtime_state st = { 0 };
    t("nothing plugged in", &st, "disconnected\n", "", "discharging", false);
    t("a TV that says what it is", &st, "connected\n", "xxxxxxxxxxxx", "discharging", false);
    t("silent on the charger: it has the 5 V already", &st, "connected\n", "", "full", false);
    t("silent on battery: 5 V", &st, "connected\n", "", "discharging", true);
    t("it answers now: the 5 V stays", &st, "connected\n", "xxxxxxxxxxxx", "discharging", true);
    t("the charger comes: not ours any more", &st, "connected\n", "xxxxxxxxxxxx", "charging", false);
    t("and goes: again", &st, "connected\n", "xxxxxxxxxxxx", "discharging", true);
    st.idle_stage = IDLE_SLEEPING;
    t("off in sleep", &st, "connected\n", "xxxxxxxxxxxx", "discharging", false);
    st.idle_stage = IDLE_ACTIVE;
    t("unplugged: off", &st, "disconnected\n", "", "discharging", false);
    st.cfg.hdmi_5v = true;
    t("the setting: on with nothing plugged in", &st, "disconnected\n", "", "discharging", true);
    return fails != 0;
}
EOC
} > "$T/t.c"
mkdir "$T/tv"
cc -std=gnu17 -Wall -Wextra -o "$T/t" "$T/t.c" && "$T/t"
