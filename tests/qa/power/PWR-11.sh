# title: The charging screen of a console that is off shows the percentage nuubOS shows
# level: nightly
# layer: D
# timeout: 30
# Discord 2026-12-27: over 80 % on Home, about 50 % while charging switched off
# (the gauge's own value). The real supply's values, copied: nothing is written.
qa_restore 'rm -rf /tmp/qa-supplies'
got="$(remote 'd=/tmp/qa-supplies; mkdir -p $d/battery $d/usb; for f in status capacity voltage_now current_now; do cat /sys/class/power_supply/axp20x-battery/$f > $d/battery/$f; done; cat /sys/class/power_supply/axp20x-usb/online > $d/usb/online; nuubos-charge --level $d /proc/device-tree/model /state/battery-curve.conf $(sed -n s/^CHARGE_LIMIT=//p /state/config/nuubos-system.conf) 0; cat $d/battery/capacity; grep ^BATTERY_PERCENT= /run/nuubos/statusd.state')"
read -r shown _ <<<"$(sed -n 1p <<<"$got")"; gauge="$(sed -n 2p <<<"$got")"; home="$(kv BATTERY_PERCENT <<<"$got")"
qa_log "charging screen $shown, Home $home, gauge $gauge"
check "both have a value" test -n "$shown" -a -n "$home" || qa_done
d=$((shown - home)); [ $d -lt 0 ] && d=$((-d))
# Home's is smoothed over ten minutes, this one is a single reading.
check "within 8 points of Home's" test $d -le 8
qa_done
