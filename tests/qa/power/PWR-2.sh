# title: Power HDMI Adapters: the AXP717 boost follows the setting on battery, stays off on the charger, PI16 never moves
# level: nightly
# layer: D
# timeout: 60
# covers: daemon:systemd:SET
# Kernel 0116 hdmi-5v (boost only: with the PI16 VBUS switch on the PMIC no
# longer sees a charger, CubeXX 2026-12-17). Never touches the user's files:
# the setting is put back as it was.
qa_require_idle
st="$(remote 'nuubos-systemctl status')"
[ "$(kv hdmi_5v.supported <<<"$st")" = 1 ] || qa_skip "no hdmi-5v output in this kernel/DT"
orig="$(kv hdmi_5v <<<"$st")"
qa_restore "nuubos-systemctl set-hdmi-5v ${orig:-0}"
qa_touched "Power HDMI Adapters switched on and off, back to ${orig:-0} after"
boost() { local v; v="$(remote 'i2cget -f -y 0 0x34 0x19')"; echo $(( (v >> 4) & 1 )); }
pi16() { remote 'mount | grep -q debugfs || mount -t debugfs none /sys/kernel/debug; grep usb0-vbus /sys/kernel/debug/gpio' | awk '{ print $NF }'; }
bstate="$(kv battery.state <<<"$st")"
check "set on: OK" test "$(remote 'nuubos-systemctl set-hdmi-5v 1')" = OK
sleep 1
on="$(remote 'nuubos-systemctl status' | kv hdmi_5v.on)"
if [ "$bstate" = discharging ]; then
    check "on battery: hdmi_5v.on=1" test "$on" = 1
    check "on battery: boost enabled (AXP717 0x19 bit 4)" test "$(boost)" = 1
else
    check "on the charger ($bstate): hdmi_5v.on=0" test "$on" = 0
fi
check "PI16 VBUS switch stays off" test "$(pi16)" = lo
check "set off: OK" test "$(remote 'nuubos-systemctl set-hdmi-5v 0')" = OK
sleep 1
check "off: hdmi-5v state disabled" test "$(remote 'cat /sys/devices/platform/hdmi-5v/state')" = disabled
check "off: boost disabled" test "$(boost)" = 0
check "off: hdmi_5v.on=0" test "$(remote 'nuubos-systemctl status' | kv hdmi_5v.on)" = 0
qa_done
