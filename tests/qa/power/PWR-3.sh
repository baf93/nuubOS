# title: Battery log: statusd keeps one line a minute, written to USERDATA in groups (community rundowns, sent with Diagnostics)
# level: nightly
# layer: D
# timeout: 240
# Read-only: the log is statusd's own (user decision 2026-12-17).
log=/userdata/.nuubos/logs/battery.csv
# SIGUSR2: write what is in RAM now (nuubos-diag and a sleep do the same).
age() { remote "kill -USR2 \$(cat /run/nuubos/statusd.pid); sleep 0.2; l=\$(grep -v '^#' $log | tail -n 1); echo \"\$l\""; }
# A fresh boot or a statusd restart writes its first line at the next minute.
for _ in $(seq 1 14); do remote "test -s $log" && break; sleep 10; done
check "battery log exists ($log)" remote "test -s $log"
check "the log was read at this start (learning, last value), also when it mounts late" remote "test -e /run/nuubos/battery-learned"
check "header names the columns" bash -c "remote 'head -n 1 $log' | grep -q '^# nuubOS battery log: time,boot_s,status,gauge_pct,shown_pct,voltage_mv'"
first="$(age)"
for _ in $(seq 1 14); do [ "$(age)" != "$first" ] && break; sleep 10; done
last="$(age)"
a="$(remote "wc -c < $log")"; sleep 65; b="$(remote "wc -c < $log")"
low="$(cut -d, -f5 <<<"$last")"
[ "${low:-100}" -le 16 ] || check "minutes wait in RAM, not a card write each" test "$a" = "$b"
check "a new line within two minutes" test "$last" != "$first"
check "line has 11 fields ($last)" test "$(awk -F, '{ print NF }' <<<"$last")" = 11
mv="$(cut -d, -f6 <<<"$last")"
check "voltage in a battery range ($mv mV)" test "${mv:-0}" -ge 3000 -a "${mv:-0}" -le 4500
qa_done
