# title: The list of what the console has (nuubos-capabilities) is there and right
# level: nightly
# layer: D
# timeout: 30
# docs/dev/platform.md "What a console has": the menus hide what is not in it,
# so a device that works and is missing from the list is an error.
list="$(remote 'cat /run/nuubos/capabilities')"
val() { printf '%s\n' "$list" | sed -n "s/^$1=//p"; }
for k in wifi bluetooth hdmi sticks lid vibration; do
    check "$k is a number ($(val $k))" expr "$(val $k)" : '[0-9][0-9]*$'
done
there() { remote "[ -e $1 ]" 2>/dev/null; }
if there /sys/class/net/wlan0; then check "Wi-Fi works and is listed" test "$(val wifi)" = 1; fi
if there /sys/class/bluetooth/hci0; then check "Bluetooth works and is listed" test "$(val bluetooth)" = 1; fi
if remote 'ls /sys/class/drm/*-HDMI-A-1/status' >/dev/null 2>&1; then check "HDMI works and is listed" test "$(val hdmi)" = 1; fi
check "no unfinished file left" remote '[ ! -e /run/nuubos/capabilities.new ]'
qa_done
