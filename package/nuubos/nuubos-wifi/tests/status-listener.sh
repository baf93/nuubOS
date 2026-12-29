#!/bin/sh
# Host test: a wpa_supplicant started by wifid gets statusd's event listener
# (Wi-Fi turned on after a start with it off left the icon "not connected"),
# one that runs already does not, and neither at boot, before statusd.
# Run: sh package/nuubos/nuubos-wifi/tests/status-listener.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../src/wifid.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
printf '#!/bin/sh\necho "$1" >> "%s/called"\n' "$T" > "$T/S48"
printf '#!/bin/sh\nexit 0\n' > "$T/wpa_supplicant"
chmod +x "$T/S48" "$T/wpa_supplicant"
: > "$T/conf"
{
    cat <<EOC
#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>
#define WIFI_IFACE "wlan0"
#define WPA_CONF "$T/conf"
#define STATUSD_PIDFILE "$T/pid"
#define STATUS_SERVICE "$T/S48"
static bool running;
static bool wpa_ping(void) { bool r = running; running = true; return r; }
static bool open_wpa_monitor(void) { return true; }
static void close_wpa_monitor(void) {}
static void set_user_disconnected(bool d) { (void)d; }
static bool rewrite_wpa_config(const char *a, const char *b, const char *c, bool d, bool e)
{ (void)a; (void)b; (void)c; (void)d; (void)e; return true; }
EOC
    sed -n '/^static void restart_status_listener(/,/^}$/p; /^static bool ensure_wpa_running(void)$/,/^}$/p' "$SRC"
    echo 'int main(int argc, char **argv) { (void)argv; running = argc > 1; return !ensure_wpa_running(); }'
} > "$T/t.c"
cc -Wall -Werror -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
FAIL=0
run() # WHAT EXPECTED [ARG]
{
    rm -f "$T/called"
    PATH="$T:$PATH" "$T/t" $3 || { echo "[FAIL] $1: refused"; FAIL=1; }
    I=0
    while [ ! -e "$T/called" ] && [ "$I" -lt 5 ]; do sleep 0.1; I=$((I + 1)); done
    GOT="$(cat "$T/called" 2>/dev/null)"
    if [ "$GOT" = "$2" ]; then echo "[PASS] $1"; else echo "[FAIL] $1: '$GOT', expected '$2'"; FAIL=1; fi
}
run "at boot, before statusd: left to S44" ""
: > "$T/pid"
run "new wpa_supplicant: listener started" start
run "already running: nothing" "" already
exit "$FAIL"
