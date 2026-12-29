#!/bin/bash
# endure.sh NAME N [lid|power]: N sleeps and wakes; for each the kernel's suspend count, one line per failure, memory at the ends
cd ~/nuubos-diag/miniflip/full; n=$1; c=$2; how=${3:-lid}; bad=0
q() { python3 -I sh.py $n ${2:-6} "$1" | tr -d '\r' | grep -a '^@@' | tail -1; }
st() { q 'echo "@@ $(cat /sys/power/suspend_stats/success) $(cat /sys/power/suspend_stats/fail) $(sed -n "s/^MemAvailable: *//p" /proc/meminfo) $(nuubos-emuctl status | head -1)"'; }
mon() { python3 -I sh.py $n .2 "@$1" >/dev/null; }
echo "start: $(st)"; last=$(st | awk '{print $2}')
for i in $(seq $c); do
  if [ $how = lid ]; then mon "sendkey l 5000"; sleep 9; else mon "sendkey f12 300"; sleep 6; mon "sendkey f12 300"; sleep 3; fi
  s=$(st); k=$(echo $s | awk '{print $2}'); [ "$k" = $((last+1)) ] || { bad=$((bad+1)); echo "cycle $i: $s (before $last)"; }; last=${k:-$last}
done; echo "end: $(st) bad=$bad/$c"
