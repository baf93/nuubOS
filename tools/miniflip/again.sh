#!/bin/bash
# again.sh NAME... : these tests once more, two at a time, as all.sh
cd ~/nuubos-diag/miniflip; w() { while ! ./free.sh >/dev/null; do sleep 20; done; }; export -f w
for n in "$@"; do case $n in giorno) echo "$n|giorno/test.sh";; menu|start|cut|guard) echo "$n|boot/test.sh $n";; misure) echo "$n|./meas74.sh hung";; small) echo "$n|./run74.sh f";; ge) echo "$n|ge/test.sh";; esac; done |
xargs -d '\n' -P 2 -I{} bash -c 'L="{}"; w; eval "${L#*|}" > build/all/${L%%|*}.log 2>&1'
for n in "$@"; do echo "== $n"; tr -d '\r' < build/all/$n.log | grep -aE '^NBSTART|T (PASS|FAIL|END)|panic -|premi|^fine|dormito|^uso|flash' | cut -c1-170; done
