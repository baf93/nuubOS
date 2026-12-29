#!/bin/sh
# Host test: wifid creates and removes the user-disconnect marker, and
# reports disconnected (not connecting) while it stands. The functions are
# taken from wifid.c and built against stubs.
# Run: sh package/nuubos/nuubos-wifi/tests/user-disconnect.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../src/wifid.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir "$T/wlan0"

func() # NAME: the definition (not a prototype) of one function of wifid.c
{
    awk -v f="$1" '$0 ~ "^static [a-z]+ \\*?" f "\\(" { p = 1; b = "" }
        p { b = b $0 "\n" }
        p && /;$/ && b !~ /\{/ { p = 0 }
        p && /^}/ { printf "%s", b; exit }' "$SRC"
}

{
    cat <<EOC
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#define WIFI_IFACE "wlan0"
#define WPA_KEY_MGMT_PERSONAL "x"
#define USER_DISCONNECT_FILE "$T/marker"
#define WIFI_ASLEEP_FILE "$T/asleep"
EOC
    cat <<'EOC'
struct wifi_state { bool enabled; char state[24]; char ssid[128]; char ipv4[16]; };
static const char *wpa_state = "";
static bool wpa_ok = true;
static int saved_id = -1;
static void copy_string(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s); }
static int run_capture(char *const argv[], char *out, size_t n)
{
    if (strcmp(argv[3], "status") == 0) snprintf(out, n, "wpa_state=%s\n", wpa_state);
    else snprintf(out, n, wpa_ok ? "OK\n" : "FAIL\n");
    return 0;
}
static int run_quiet(char *const argv[]) { (void)argv; return 0; }
static int write_resolv_conf(const char *s) { (void)s; return 0; }
static bool write_enabled_preference(bool e) { (void)e; return true; }
static bool read_enabled_preference(void) { return true; }
static bool up = true;
static bool interface_up(const char *i) { (void)i; return up; }
/* The radio's own supply (Mini Flip): here none. */
static unsigned int if_nametoindex(const char *i) { (void)i; return 1; }
static bool hosting;
static bool direct_hosting(void) { return hosting; }
static bool radio_has_power_switch(void) { return false; }
static void radio_power(bool on) { (void)on; }
static bool ensure_wpa_running(void) { return true; }
static void apply_sae_pwe(void) {}
static void refresh_signal_strength(struct wifi_state *s) { (void)s; }
static bool valid_ssid(const char *s) { return s[0] != '\0'; }
static bool valid_password(const char *p) { (void)p; return true; }
static bool network_is_wpa3_only(const char *s) { (void)s; return false; }
static int wpa_network_id_for_ssid(const char *s) { (void)s; return saved_id; }
static bool wpa_select_network(int id) { (void)id; return wpa_ok; }
static bool wpa_remove_network(int id) { (void)id; return true; }
static int wpa_add_network(void) { return 1; }
static bool wpa_set_network(int i, const char *f, const char *v) { (void)i; (void)f; (void)v; return true; }
static void quote_wpa_value(const char *i, char *o, size_t n) { snprintf(o, n, "%s", i); }
static bool rewrite_wpa_config(const char *a, const char *b, const char *c, bool d, bool e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; return true; }
static void wps_bssid_for_ssid(const char *s, char *b, size_t n) { (void)s; if (n) b[0] = '\0'; }
EOC
    for f in set_user_disconnected refresh_state connect_network set_enabled disconnect_current start_wps; do
        func "$f" | sed "s|\"/sys/class/net/\" WIFI_IFACE|\"$T/wlan0\"|"
    done
    cat <<'EOC'
static int fails;
static char err[128];
static void check(const char *what, bool ok)
{
    printf("[%s] %s\n", ok ? "PASS" : "FAIL", what);
    fails += !ok;
}
static bool marked(void) { return access(USER_DISCONNECT_FILE, F_OK) == 0; }
static bool shows(const char *wpa, const char *want)
{
    struct wifi_state s;
    wpa_state = wpa;
    refresh_state(&s);
    return strcmp(s.state, want) == 0;
}
static void disconnect(void) { disconnect_current(err, sizeof(err)); }
int main(void)
{
    check("no marker: a scan shows connecting", shows("SCANNING", "connecting"));
    disconnect();
    check("Disconnect marks", marked());
    check("marked: a scan shows disconnected", shows("SCANNING", "disconnected"));
    check("marked: a real link still shows connected", shows("COMPLETED", "connected"));
    hosting = true;
    check("a direct network of our own shows hotspot", shows("COMPLETED", "hotspot"));
    hosting = false;
    check("marked: interface disabled still shows off", shows("INTERFACE_DISABLED", "off"));
    check("new network: Connect clears", connect_network("a", "", false, err, sizeof(err)) && !marked());
    disconnect();
    saved_id = 1;
    check("saved network: Connect clears", connect_network("a", "", false, err, sizeof(err)) && !marked());
    disconnect();
    wpa_ok = false;
    check("failed Connect keeps it", !connect_network("a", "", false, err, sizeof(err)) && marked());
    check("failed WPS keeps it", !start_wps("", err, sizeof(err)) && marked());
    wpa_ok = true;
    check("WPS start clears", start_wps("", err, sizeof(err)) && !marked());
    check("Wi-Fi off marks", set_enabled(false, err, sizeof(err)) && marked());
    check("Wi-Fi on clears", set_enabled(true, err, sizeof(err)) && !marked());
    wpa_ok = false;
    disconnect();
    check("refused Disconnect does not mark", !marked());
    wpa_ok = true;
    set_enabled(true, err, sizeof(err));
    up = false;
    check("card gone: off", shows("INTERFACE_DISABLED", "off"));
    fclose(fopen(WIFI_ASLEEP_FILE, "w"));
    check("waking up, card still starting: connecting", shows("INTERFACE_DISABLED", "connecting"));
    return fails != 0;
}
EOC
} > "$T/t.c"
cc -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
"$T/t"
