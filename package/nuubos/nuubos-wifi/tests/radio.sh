#!/bin/sh
# Host test: wifid follows a radio on USB that is plugged in, pulled out or
# back after a sleep under another index (Reddit, RG28XX, 2026-12-29).
# Run: sh package/nuubos/nuubos-wifi/tests/radio.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../src/wifid.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
{
    cat <<EOC
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define WIFI_IFACE "wlan0"
#define WPA_CTRL_SOCKET "$T/none"
static unsigned int radio_index, now;
static bool wanted = true;
static int refresh_requested;
static char did[200];
static void add(const char *s) { strcat(did, s); strcat(did, " "); }
static unsigned int if_nametoindex(const char *n) { (void)n; return now; }
static int run_capture(char *const a[], char *o, size_t n) { (void)o; (void)n; add(a[3]); return 0; }
static int run_quiet(char *const a[]) { add(a[4]); return 0; }
static void stop_dhcp(void) { add("dhcp-off"); }
static void close_wpa_monitor(void) {}
static bool read_enabled_preference(void) { return wanted; }
static bool ensure_wpa_running(void) { add("wpa"); return true; }
static void apply_sae_pwe(void) {}
static void refresh_statusd(void) { add("status"); }
static bool cut;
static void radio_power(bool on) { if (cut) add(on ? "supply-on" : "supply-off"); }
EOC
    sed -n '/^static void start_radio(void)$/,/^}$/p; /^static void radio_changed(void)$/,/^}$/p' "$SRC"
    cat <<'EOC'
static int fail;
static void is(const char *what, unsigned int index, const char *want)
{
    did[0] = 0; refresh_requested = 0; now = index;
    radio_changed();
    bool ok = !strcmp(did, want) && refresh_requested == (*want != 0);
    printf("[%s] %s: %s\n", ok ? "PASS" : "FAIL", what, did);
    fail |= !ok;
}
int main(void)
{
    is("no radio", 0, "");
    is("plugged in", 5, "up wpa status ");
    is("another link event", 5, "");
    is("another index", 6, "dhcp-off terminate up wpa status ");
    is("pulled out", 0, "dhcp-off terminate status ");
    wanted = false;
    is("plugged in with Wi-Fi off", 7, "down status ");
    is("pulled out with Wi-Fi off", 0, "dhcp-off terminate status ");
    cut = true;
    is("start with Wi-Fi off, radio with a supply of its own", 8, "down supply-off status ");
    return fail;
}
EOC
} > "$T/t.c"
cc -Wall -Werror -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
"$T/t"
