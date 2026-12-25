# title: Hold Power to Turn On: every value reaches the PMIC, the sleep and forced power-off times next to it stay as they are, the choice is kept
# level: nightly
# layer: D
# timeout: 60
# covers: daemon:systemd:SET
# AXP717 REG 26: bits 1:0 = how long the key is held to start (128 ms, 512 ms,
# 1 s, 2 s), bits 5:2 = other times. The start itself needs a finger.
qa_require_idle
orig="$(remote 'nuubos-systemctl status' | kv power_on_hold)"
[ -n "$orig" ] || { qa_skip "no power_on_hold in this systemd"; qa_done; }
qa_restore "nuubos-systemctl set-power-on-hold $orig"
qa_touched "Hold Power to Turn On changed for a moment, back to $orig ms after"
reg() { echo $(( $(remote 'i2cget -f -y 0 0x34 0x26') )); }
others=$(( $(reg) & ~3 )); level=0
for ms in 128 512 1000 2000; do
    check "$ms ms: OK" test "$(remote "nuubos-systemctl set-power-on-hold $ms")" = OK
    r="$(reg)"
    check "$ms ms: the PMIC has it, the rest untouched ($r)" test "$r" = $(( others | level ))
    check "$ms ms: kept in the settings" remote "grep -qx POWER_ON_HOLD=$ms /state/config/nuubos-system.conf"
    level=$((level + 1))
done
check "another value is refused" remote 'nuubos-systemctl set-power-on-hold 300 2>&1 | grep -q ^ERR'
remote "nuubos-systemctl set-power-on-hold $orig" >/dev/null
check "at the end the PMIC has the user's value again" test "$(( $(reg) & 3 ))" = "$(case "$orig" in 128) echo 0;; 512) echo 1;; 1000) echo 2;; *) echo 3;; esac)"
qa_done
