#!/bin/sh
# Host test: resume_wifi() of nuubos-suspend reassociates a dropped link but
# leaves a Disconnect the user asked for alone.
# Run: sh package/nuubos/nuubos-wifi/tests/resume.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SUSPEND="$HERE/../../../../board/nuubos/common/rootfs-overlay/usr/sbin/nuubos-suspend"
FUNC="$(sed -n '/^resume_wifi()$/,/^}$/p' "$SUSPEND")"
[ -n "$FUNC" ] || { echo "[FAIL] resume_wifi not found"; exit 1; }
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
FAIL=0

# The device paths do not exist on the host: point them into the sandbox.
mkdir -p "$T/net/wlan0"
eval "$(printf '%s\n' "$FUNC" | sed -e "s|/sys/class/net/|$T/net/|g" \
    -e "s|/etc/init.d/|$T/init.d/|g" -e "s|/run/nuubos/|$T/run/|g")"
suspend_log() { :; }
wpa_cli()
{
    case "$3" in
        status) echo "wpa_state=$STATE" ;;
        *) echo "$3" >> "$T/calls" ;;
    esac
}

run() # WHAT STATE EXPECTED_CALLS
{
    STATE="$2"
    : > "$T/calls"
    resume_wifi
    GOT="$(cat "$T/calls")"
    if [ "$GOT" = "$3" ]; then echo "[PASS] $1"; else echo "[FAIL] $1: wpa_cli '$GOT'"; FAIL=1; fi
}

WIFI_USER_DISCONNECT="$T/user-disconnected"
run "dropped link is reassociated" SCANNING reassociate
run "connected link is left alone" COMPLETED ""
: > "$WIFI_USER_DISCONNECT"
run "user disconnect stays" DISCONNECTED ""
run "user disconnect stays while scanning" SCANNING ""
grep -q '^#define USER_DISCONNECT_FILE "/run/nuubos/wifi-user-disconnected"$' "$HERE/../src/wifid.c" &&
    grep -q '^WIFI_USER_DISCONNECT=/run/nuubos/wifi-user-disconnected$' "$SUSPEND" ||
    { echo "[FAIL] wifid and nuubos-suspend disagree on the marker path"; FAIL=1; }
[ "$(cat "$HERE/../src/wifid.c" "$HERE/../../nuubos-status/src/statusd.c" | grep -c '^#define WIFI_ASLEEP_FILE "/run/nuubos/wifi-asleep"$')" = 2 ] &&
    grep -q '^WIFI_ASLEEP=/run/nuubos/wifi-asleep$' "$SUSPEND" ||
    { echo "[FAIL] the daemons and nuubos-suspend disagree on the sleep marker"; FAIL=1; }

# The interface is down across the sleep and back up in the background, but
# only if it was up (Wi-Fi off stays off).
eval "$(sed -n '/^wifi_is_up()$/,/^}$/p;/^wake_wifi()$/,/^}$/p' "$SUSPEND" | sed "s|/sys/class/net/|$T/net/|g")"
ip() { echo "$*" >> "$T/ip"; }
resume_wifi() { :; }
WIFI_ASLEEP="$T/asleep"
echo 0x1003 > "$T/net/wlan0/flags"
if wifi_is_up; then echo "[PASS] interface up seen"; else echo "[FAIL] interface up not seen"; FAIL=1; fi
echo 0x1002 > "$T/net/wlan0/flags"
if wifi_is_up; then echo "[FAIL] interface down taken as up"; FAIL=1; else echo "[PASS] interface down seen"; fi
for WIFI_WAS_UP in 1 0; do
    : > "$T/ip"; : > "$WIFI_ASLEEP"
    wake_wifi; wait
    WANT=""; [ "$WIFI_WAS_UP" = 1 ] && WANT="link set wlan0 up"
    if [ "$(cat "$T/ip")" = "$WANT" ] && [ ! -e "$WIFI_ASLEEP" ]; then
        echo "[PASS] after the sleep, up before = $WIFI_WAS_UP"
    else
        echo "[FAIL] after the sleep, up before = $WIFI_WAS_UP: '$(cat "$T/ip")'"; FAIL=1
    fi
done
exit "$FAIL"
