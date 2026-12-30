#!/bin/sh
# Host test: the direct network of two consoles (src/direct.h): the course of
# host and guest, and that every way out leaves nothing behind.
# Run: sh package/nuubos/nuubos-wifi/tests/direct.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
sed 's#"/run/nuubos/#"'"$T"'/#; s#"/proc/sys#"'"$T"'/none#' "$HERE/../src/direct.h" > "$T/direct.h"
cat > "$T/t.c" <<EOC
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#define WIFI_IFACE "wlan0"
#define MAX_CAPTURE 32768
#define WIFI_ASLEEP_FILE "$T/asleep"
#define USER_DISCONNECT_FILE "$T/disconnected"
EOC
cat >> "$T/t.c" <<'EOC'
struct wifi_state { char state[24], ssid[128]; };
static uint64_t now_ms = 1000;
static unsigned int radio_index = 3;
static bool scan_in_flight, wanted = true, filter = true;
static int refresh_requested, power_save_dirty, stations;
static char ip_ssid[128], did[4000];
static void add(const char *s) { strcat(did, s); strcat(did, " "); }
static uint64_t monotonic_ms(void) { return now_ms; }
static void copy_string(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s); }
static int run_capture(char *const a[], char *o, size_t n)
{
    snprintf(o, n, "OK");
    if (!strcmp(a[0], "iw")) { *o = 0; for (int i = 0; i < stations; i++) strcat(o, "Station aa\n"); return 0; }
    if (!strcmp(a[3], "get_capability")) snprintf(o, n, "AP MESH");
    else if (strcmp(a[3], "scan_results")) add(a[3]);
    return 0;
}
static int run_quiet(char *const a[]) { add(a[0]); add(a[1]); return 0; }
static void stop_dhcp(void) {}
static bool write_resolv_conf(const char *d) { (void)d; return true; }
static bool wpa_ping(void) { return true; }
static void apply_sae_pwe(void) {}
static void refresh_statusd(void) {}
static bool read_enabled_preference(void) { return wanted; }
static bool ensure_wpa_running(void) { return true; }
static bool file_contains(const char *p, const char *n) { (void)p; (void)n; return true; }
static void abort_scan(void) {}
static int wpa_add_network(void) { return 7; }
static bool wpa_set_network(int i, const char *f, const char *v) { (void)i; add(f); add(v); return true; }
static bool wpa_select_network(int i) { (void)i; add("select"); return true; }
static void set_user_disconnected(bool d) { (void)d; }
#include "firewall_stub.h"
#include "direct.h"
static int fail;
static void is(const char *what, bool ok) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fail |= !ok; }
static bool gone(void) { return direct.role == DIRECT_NONE && access(DIRECT_FILE, F_OK) != 0 && strstr(did, "reconfigure ") && strstr(did, "reconnect ") && strstr(did, "open ") && strstr(did, "modprobe -r ") > strstr(did, "open "); }
static struct wifi_state at(const char *state, const char *ssid)
{
    struct wifi_state s;
    snprintf(s.state, sizeof(s.state), "%s", state);
    snprintf(s.ssid, sizeof(s.ssid), "%s", ssid);
    return s;
}
int main(void)
{
    char e[160] = "";
    struct wifi_state s;

    is("names", direct_name("nuubOS-0042") && !direct_name("nuubOS-42") && !direct_name("nuubOS-004a") && !direct_name("Home"));
    is("codes", direct_code("004200") && !direct_code("0042") && !direct_code("00420\""));
    is("the free channel", direct_channel("bssid / frequency\naa:bb:cc:dd:ee:ff\t2412\t-40\t[ESS]\tx\naa:bb:cc:dd:ee:ff\t2437\t-80\t[ESS]\ty\naa:bb:cc:dd:ee:f1\t2462\t-60\t[ESS]\tz\n") == 2437);
    is("nothing around", direct_channel("") == 2412);

    is("host starts", direct_start(DIRECT_HOST, "", "", e, sizeof(e)) && direct_name(direct.name) && direct_code(direct.code) && !direct.up);
    is("WPA3 only, as an access point", strstr(did, "key_mgmt SAE") && strstr(did, "ieee80211w 2") && strstr(did, "mode 2") && !strstr(did, "psk"));
    is("the filter before the network", strstr(did, "filter ") && strstr(did, "filter ") < strstr(did, "select"));
    s = at("hotspot", direct.name); direct_step(&s);
    is("host is up, with its address service", direct.up && direct.dhcpd > 0);
    pid_t server = direct.dhcpd;
    stations = 1; direct_event("AP-STA-CONNECTED aa"); direct_step(&s);
    is("a guest", direct.guests == 1 && direct.due_ms == 0);
    now_ms += 3600000; direct_step(&s);
    is("open as long as someone is there", direct.up);
    stations = 0; direct_event("AP-STA-DISCONNECTED aa"); direct_step(&s);
    now_ms += DIRECT_ALONE_MS; did[0] = 0; direct_step(&s);
    is("alone for a quarter of an hour: home again", gone() && !strcmp(direct.ended, "alone"));
    is("the address service ended with it", waitpid(server, NULL, 0) == server);

    did[0] = 0;
    is("guest joins", direct_start(DIRECT_GUEST, "nuubOS-0042", "123456", e, sizeof(e)) && strstr(did, "sae_password \"123456\"") && !strstr(did, "mode "));
    direct_event("CTRL-EVENT-AUTH-REJECT aa:bb auth_type=3 auth_transaction=2 status_code=15");
    is("wrong code: home again, and said", gone() && !strcmp(direct.ended, "code"));
    direct_start(DIRECT_GUEST, "nuubOS-0042", "123456", e, sizeof(e));
    s = at("connecting", ""); direct_step(&s); now_ms += DIRECT_JOIN_MS; did[0] = 0; direct_step(&s);
    is("not there: home again", gone() && !strcmp(direct.ended, "failed"));
    direct_start(DIRECT_GUEST, "nuubOS-0042", "123456", e, sizeof(e));
    s = at("connected", "nuubOS-0042"); direct_step(&s);
    is("guest is up, no address service", direct.up && direct.dhcpd == 0);
    s = at("connecting", ""); direct_step(&s); now_ms += 5000; direct_step(&s);
    is("a moment without it is nothing", direct.up);
    s = at("connected", "nuubOS-0042"); direct_step(&s); now_ms += 60000; direct_step(&s);
    is("back in time", direct.up);
    s = at("connecting", ""); direct_step(&s); now_ms += DIRECT_LOST_MS; did[0] = 0; direct_step(&s);
    is("the other console closed it: home again", gone() && !strcmp(direct.ended, "lost"));

    direct_start(DIRECT_HOST, "", "", e, sizeof(e));
    close(open(WIFI_ASLEEP_FILE, O_CREAT | O_WRONLY, 0600)); did[0] = 0; direct_step(&s); unlink(WIFI_ASLEEP_FILE);
    is("a sleep ends it", gone());
    filter = false; did[0] = 0;
    is("no filter, no network", !direct_start(DIRECT_HOST, "", "", e, sizeof(e)) && gone() && !strstr(did, "select"));
    filter = true; wanted = false;
    is("not with Wi-Fi off", !direct_start(DIRECT_HOST, "", "", e, sizeof(e)) && direct.role == DIRECT_NONE);
    return fail;
}
EOC
cat > "$T/firewall_stub.h" <<'EOC'
#define NUUBOS_WIFI_FIREWALL_H
static bool firewall_apply(const char *i, bool h) { (void)i; (void)h; add("filter"); return filter; }
static bool firewall_open(void) { add("open"); return true; }
EOC
sed -i '/#include "firewall.h"/d' "$T/direct.h"
cc -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation -I"$T" -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
"$T/t" 2>/dev/null
