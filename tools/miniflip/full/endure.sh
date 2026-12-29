#!/bin/bash
# endure.sh NAME N [lid|power]: N sleeps and wakes; for each the kernel's suspend count, one line per failure, memory at the ends
cd ~/nuubos-diag/miniflip/full; n=$1; c=$2; how=${3:-lid}; bad=0
q() { python3 -I sh.py $n ${2:-6} "$1" | tr -d '\r' | grep -a '^@@' | tail -1; }
st() { q 'echo "@@ $(cat /sys/power/suspend_stats/success) $(cat /sys/power/suspend_stats/fail) $(sed -n "s/^MemAvailable: *//p" /proc/meminfo) $(nuubos-emuctl status | head -1)"'; }
mon() { python3 -I sh.py $n .2 "@$1" >/dev/null; }
slept() { grep -c 'self refresh on' $n.out; }; woke() { grep -c 'self refresh off' $n.out; }
till() { for t in $(seq $(($3*2))); do [ $($2) -ge $1 ] && return 0; sleep .5; done; return 1; }
echo "start: $(st)"; last=$(st | awk '{print $2}')
for i in $(seq $c); do
  # the emulator says when the memory sleeps and when it is back: the power key only then, a second press on the way down is lost
  o=$(slept); if [ $how = lid ]; then mon "sendkey l 9000"; till $((o+1)) slept 30; else mon "sendkey f12 300"; till $((o+1)) slept 30 || { echo "cycle $i: did not sleep"; bad=$((bad+1)); continue; }; sleep 1; mon "sendkey f12 300"; fi
  till $((o+1)) woke 20 || { echo "cycle $i: did not wake"; bad=$((bad+1)); continue; }; sleep 2
  s=; for t in 1 2 3 4 5; do s=$(st); [ -n "$s" ] && break; done; [ -n "$s" ] || { echo "cycle $i: no answer"; bad=$((bad+1)); continue; }
  k=$(echo $s | awk '{print $2}'); [ "$k" = $((last+1)) ] || { bad=$((bad+1)); echo "cycle $i: $s (before $last)"; }; last=${k:-$last}
done; q 'echo "@@ last failure: $(cat /sys/power/suspend_stats/last_failed_errno) $(cat /sys/power/suspend_stats/last_failed_step) dev=$(cat /sys/power/suspend_stats/last_failed_dev)"'
echo "end: $(st) bad=$bad/$c"
