# title: Bluetooth: adapter present, not blocked, daemons running
# level: rc
# layer: D
# timeout: 30
out="$(remote 'ls /sys/class/bluetooth/; for r in /sys/class/rfkill/*; do [ "$(cat $r/type)" = bluetooth ] && echo "rfkill_hard=$(cat $r/hard) rfkill_soft=$(cat $r/soft)"; done; ps -o comm= | grep -E "^(bluetoothd|nuubos-bluetoot)$" | sort -u | tr "\n" " "')"
check "adapter hci0 present" grep -q '^hci0$' <<<"$out"
check "not blocked by rfkill" grep -q 'rfkill_hard=0' <<<"$out"
check "bluetoothd running" grep -q 'bluetoothd ' <<<"$out"
check "nuubos-bluetoothd running" grep -q 'nuubos-bluetoot' <<<"$out"
qa_done
