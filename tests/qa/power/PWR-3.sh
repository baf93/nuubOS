# title: Battery log: statusd writes one line a minute to USERDATA (community rundowns, sent with Diagnostics)
# level: nightly
# layer: D
# timeout: 150
# Read-only: the log is statusd's own (user decision 2026-12-17).
log=/userdata/.nuubos/logs/battery.csv
age() { remote "l=\$(grep -v '^#' $log | tail -n 1); echo \"\$l\"" ; }
# A fresh boot or a statusd restart writes its first line at the next minute.
for _ in $(seq 1 14); do remote "test -s $log" && break; sleep 10; done
check "battery log exists ($log)" remote "test -s $log"
check "header names the columns" bash -c "remote 'head -n 1 $log' | grep -q '^# nuubOS battery log: time,boot_s,status,gauge_pct,shown_pct,voltage_mv'"
first="$(age)"
for _ in $(seq 1 14); do [ "$(age)" != "$first" ] && break; sleep 10; done
last="$(age)"
check "a new line within two minutes" test "$last" != "$first"
check "line has 11 fields ($last)" test "$(awk -F, '{ print NF }' <<<"$last")" = 11
mv="$(cut -d, -f6 <<<"$last")"
check "voltage in a battery range ($mv mV)" test "${mv:-0}" -ge 3000 -a "${mv:-0}" -le 4500
qa_done
