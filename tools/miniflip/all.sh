#!/bin/bash
# all.sh [f] : every test of the new kernel, two at a time (each only when Beacon does not need the PC); results in build/all/
cd ~/nuubos-diag/miniflip; O=build/all; rm -rf $O; mkdir -p $O
w() { while ! ./free.sh >/dev/null; do sleep 20; done; }
export -f w
boot/mk.sh > $O/mk.log 2>&1 || { echo "MK FAILED"; tail -5 $O/mk.log; exit 1; }
printf '%s\n' "mem0|LV=0 ./sleep74.sh mem 300" "mem2|LV=2 X='blocks_ssd20xd.off=0x3f blocks_ssd20xd.sleep=0xf' ./sleep74.sh mem 300" "freeze|./sleep74.sh freeze 300" \
 "start|boot/test.sh start" "cut|boot/test.sh cut" "menu|boot/test.sh menu" "guard|boot/test.sh guard" "ge|ge/test.sh" "giorno|giorno/test.sh" "misure|./meas74.sh hung" |
xargs -d '\n' -P 2 -I{} bash -c 'L="{}"; w; eval "${L#*|}" > build/all/${L%%|*}.log 2>&1'
for f in $O/*.log; do echo "== $(basename $f .log): $(grep -acE 'T PASS|^fine .* ok' $f) ok"; grep -aE 'T FAIL|panic|Oops|fine .*(ERRORE|BLOCCATA)' $f | head -8; done
