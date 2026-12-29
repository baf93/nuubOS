#!/bin/bash
# back.sh NAME : after a broken system was tried, waits for Home on the old one and says what is left
cd ~/nuubos-diag/miniflip/full; n=$1; . <(sed -n '/^sh_()/,/^what()/p' ota/cycle.sh)
for i in $(seq 100); do sleep 6; tr -d '\r' < $n.log 2>/dev/null | grep -a 'NBSTART jump b' >/dev/null && break; done; sleep 30; home; sleep 15
echo "back: $(what)"; sh_ 'echo "@@ mark=$(cat /state/mark) $(ls /state/bad.log)"'; tr -d '\r' < $n.log | grep -a 'NBSTART\|Kernel panic\|U-Boot 20' | cut -c1-150
