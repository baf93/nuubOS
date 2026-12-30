#!/bin/bash
# guard.sh NAME : one sleep and wake by the power key, the guard right after the wake, then ONE more press: must sleep
cd ~/nuubos-diag/miniflip/full; n=$1; c() { grep -c "self refresh $1" $n.out; }; k() { python3 -I sh.py $n .2 "@sendkey f12 300" >/dev/null; }
till() { for t in $(seq 60); do [ $(c $1) -ge $2 ] && return 0; sleep .5; done; echo "no '$1'"; return 1; }
o=$(c on); f=$(c off); k; till on $((o+1)); sleep 1; k; till off $((f+1)); sleep 5
python3 -I sh.py $n 6 'echo "guard: $(cat /run/nuubos/input/suppress-power 2>&1) now $(cat /proc/uptime)"' | grep -a '^guard:'
k; till on $((o+2)) && echo "second press: sleeps"; sleep 1; k; till off $((f+2)); sleep 4
python3 -I sh.py $n 6 'cat /sys/power/suspend_stats/success' | grep -a '^[0-9]'
