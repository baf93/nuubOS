#!/bin/sh
# Host test: statusd's refresh_wifi() reports a user Disconnect as
# disconnected even while wpa_supplicant scans.
# Run: sh package/nuubos/nuubos-status/tests/wifi-state.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../src/statusd.c"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT

mkdir "$T/wlan0"
{
    cat <<'EOC'
#define _GNU_SOURCE
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
struct topbar_state { char wifi_state[32]; };
static void copy_text(char *d, size_t n, const char *s) { snprintf(d, n, "%s", s); }
static void trim(char *s) { s[strcspn(s, "\r\n")] = '\0'; }
static bool read_first_line(const char *p, char *b, size_t n)
{ FILE *f = fopen(p, "r"); bool ok = f && fgets(b, (int)n, f); if (f) fclose(f); if (ok) trim(b); return ok; }
EOC
    sed -n '/^static void refresh_wifi(/,/^}$/p' "$SRC" | sed "s|/sys/class/net/wlan0|$T/wlan0|"
    echo 'int main(void) { struct topbar_state s; refresh_wifi(&s); puts(s.wifi_state); return 0; }'
} > "$T/t.c.body"
{
    echo "#define USER_DISCONNECT_FILE \"$T/marker\""
    echo "#define WIFI_ASLEEP_FILE \"$T/asleep\""
    echo "#define WIFI_ENABLED_FILE \"$T/enabled\""
    echo "#define WIFI_DIRECT_FILE \"$T/direct\""
    cat "$T/t.c.body"
} > "$T/t.c"
cc -o "$T/t" "$T/t.c" || { echo "[FAIL] build"; exit 1; }
printf '#!/bin/sh\necho "wpa_state=$STATE"\n' > "$T/wpa_cli"
chmod +x "$T/wpa_cli"
FAIL=0

run() # STATE EXPECTED
{
    GOT="$(STATE="$1" PATH="$T:$PATH" "$T/t")"
    if [ "$GOT" = "$2" ]; then echo "[PASS] $1 -> $2"; else echo "[FAIL] $1: $GOT, expected $2"; FAIL=1; fi
}

run SCANNING connecting
run DISCONNECTED disconnected
: > "$T/marker"
run SCANNING disconnected
run COMPLETED connected
run INTERFACE_DISABLED off
# Waking up: the card is still starting, not turned off.
rm "$T/marker"; : > "$T/asleep"
run INTERFACE_DISABLED connecting
# Started with Wi-Fi off: no wpa_supplicant answers.
rm "$T/asleep"
run "" disconnected
echo 0 > "$T/enabled"
run "" off
run COMPLETED connected
echo 1 > "$T/enabled"
run "" disconnected
# A direct network between two consoles: only the one that opened it says so.
echo host > "$T/direct"
run COMPLETED hotspot
run SCANNING connecting
echo guest > "$T/direct"
run COMPLETED connected
WIFID="$HERE/../../nuubos-wifi/src/wifid.c"
MARKER="$(grep '^#define USER_DISCONNECT_FILE ' "$SRC")"
[ -n "$MARKER" ] && [ "$MARKER" = "$(grep '^#define USER_DISCONNECT_FILE ' "$WIFID")" ] ||
    { echo "[FAIL] statusd and wifid disagree on the marker path"; FAIL=1; }
exit "$FAIL"
