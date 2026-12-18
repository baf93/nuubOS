# title: Charge limit steering: driver threshold never 100 while on, holds at the gauge at or above the limit
# level: nightly
# layer: D
# timeout: 60
# Sets the limit to 80 for a few seconds and restores the user's value.
B=/sys/class/power_supply/axp20x-battery
if ! remote "test -w $B/charge_control_end_threshold"; then
    qa_skip "no AXP717 charge limit on this console"
fi
st() { remote "nuubos-systemctl status" | sed -n "s/^$1=//p"; }
orig="$(st charge_limit)"
check "limit 80 accepted" remote "nuubos-systemctl set-charge-limit 80"
sleep 2
thr="$(remote "cat $B/charge_control_end_threshold")"
gauge="$(remote "cat $B/capacity")"
shown="$(st battery.percent)"
check "threshold in 50..99 while on ($thr)" test "${thr:-0}" -ge 50 -a "${thr:-0}" -le 99
if [ "${shown:--1}" -ge 80 ]; then
    # At or above the limit, on battery too: plugging in must not charge.
    check "shown $shown >= 80: threshold $thr holds at gauge $gauge" test "$thr" -le "$(( gauge < 99 ? gauge : 99 ))"
else
    check "shown $shown < 80: threshold $thr above gauge $gauge" test "$thr" -gt "$gauge" -o "$thr" -eq 99
fi
check "limit restored ($orig)" remote "nuubos-systemctl set-charge-limit ${orig:-100}"
# Off (100) only when that was the user's value: the check ran in a
# sub-shell without $orig or remote(), so it failed with any other limit.
if [ "${orig:-100}" = 100 ]; then
    check "off: threshold 100" test "$(remote "cat $B/charge_control_end_threshold")" = 100
fi
qa_done
