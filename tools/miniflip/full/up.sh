#!/bin/bash
# up.sh NAME SECONDS : waits for the serial login without typing (sh.py's Ctrl-C would break the start scripts), then for Home
cd ~/nuubos-diag/miniflip/full; n=$1; for i in $(seq $2); do tr -d '\r' < $n.log 2>/dev/null | grep -a 'root@nuubos' >/dev/null && { L=1; break; }; sleep 1; done; [ "$L" ] || { echo "no login yet"; exit 1; }
for i in $(seq 12); do python3 -I sh.py $n 6 '[ -e /run/nuubos/ui-ready ] && echo UI""UP' | grep -qa UIUP && { echo "Home up"; exit; }; sleep 3; done; echo "no Home"
