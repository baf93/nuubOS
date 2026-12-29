#!/bin/sh
# Host test: enter_sleep_state() of nuubos-suspend: a lid opened while the
# console falls asleep is a wake (0), a kernel that cannot sleep is a failure.
# Run: sh package/nuubos/nuubos-system/tests/suspend-race.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SUSPEND="$HERE/../../../../board/nuubos/common/rootfs-overlay/usr/sbin/nuubos-suspend"
FUNC="$(sed -n '/^enter_sleep_state()$/,/^}$/p' "$SUSPEND")"
[ -n "$FUNC" ] || { echo "[FAIL] enter_sleep_state not found"; exit 1; }
eval "$FUNC"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
FAIL=0
SLEEP_STATE=mem
suspend_log() { :; }
mkdir "$T/broken"  # a state file that cannot be written
echo 7 > "$T/count"

run() # WHAT COUNT COUNT_FILE STATE_FILE EXPECTED_RESULT EXPECTED_STATE
{
    WAKEUP_COUNT="$2" WAKEUP_COUNT_FILE="$3" POWER_STATE="$4"
    : > "$T/state"
    enter_sleep_state 2>/dev/null
    GOT="$? $(cat "$T/state")"
    if [ "$GOT" = "$5 $6" ]; then echo "[PASS] $1"; else echo "[FAIL] $1: '$GOT'"; FAIL=1; fi
}

run "no count: sleeps as before" "" "$T/count" "$T/state" 0 mem
run "no count: a failure stays a failure" "" "$T/count" "$T/broken" 1 ""
run "no event: sleeps" 7 "$T/count" "$T/state" 0 mem
run "no event: a failure stays a failure" 7 "$T/count" "$T/broken" 1 ""
# /dev/full refuses the count; /dev/null takes it, then reads as changed
run "event before the sleep: not sleeping, a wake" 7 /dev/full "$T/state" 0 ""
run "event while falling asleep: a wake" 7 /dev/null "$T/broken" 0 ""
exit $FAIL
