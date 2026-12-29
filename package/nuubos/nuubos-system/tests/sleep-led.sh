#!/bin/sh
# Host test: nuubos-suspend lets the power LED blink in every sleep but
# HyperSleep, where its pin must stay as it is (a blink at the wake, user,
# CubeXX, 2026-12-29).
# Run: sh package/nuubos/nuubos-system/tests/sleep-led.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SUSPEND="$HERE/../../../../board/nuubos/common/rootfs-overlay/usr/sbin/nuubos-suspend"
PATCH="$HERE/../../../../patches/linux/h700/0204-input-rg35xx-pro-led-steady-into-hypersleep.patch"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
FAIL=0
PART="$(sed -n '/^BLINK=Y$/,/^\[ -w "\$LED_BLINK" \]/p' "$SUSPEND")"
[ -n "$PART" ] || { echo "[FAIL] the LED part of nuubos-suspend not found"; exit 1; }
grep -q '^LED_BLINK=/sys/module/rg35xx_pro_haptics/parameters/sleep_blink$' "$SUSPEND" &&
    grep -q '^+module_param(sleep_blink, bool, 0644);$' "$PATCH" ||
    { echo "[FAIL] nuubos-suspend and the driver disagree on the parameter"; FAIL=1; }
devmem() { :; }
suspend_log() { :; }
LED_BLINK="$T/sleep_blink"

run() # STATE MODE EXPECTED
{
    SLEEP_STATE="$1"; SLEEP_MODE="$2"
    echo - > "$LED_BLINK"
    eval "$PART"
    GOT="$(cat "$LED_BLINK")"
    if [ "$GOT" = "$3" ]; then echo "[PASS] $1 $2: $3"; else echo "[FAIL] $1 $2: $GOT"; FAIL=1; fi
}
run mem hypersleep N
run mem quick Y
run freeze hypersleep Y
rm "$LED_BLINK"
eval "$PART"
[ ! -e "$LED_BLINK" ] || { echo "[FAIL] a parameter that is not there was made"; FAIL=1; }
exit "$FAIL"
