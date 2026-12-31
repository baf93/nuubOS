#!/bin/bash
# late2.sh NAME ID : seconds from launch/quit to what the screen shows, one picture a second (with emud's state)
cd ~/nuubos-diag/miniflip/full; n=$1; rm -f $n-t*.ppm; f=(); t0=$(date +%s)
p() { python3 -I sh.py $n .1 "@screendump $n-t$1.ppm" >/dev/null; f+=(-label "$1 $(( $(date +%s)-t0 ))s" $n-t$1.ppm); }
python3 -I sh.py $n 8 "nuubos-systemctl activity; nuubos-emuctl launch $2 new" >/dev/null; for i in 01 02 03 04 05 06 07 08; do p $i; sleep 1.5; done
t0=$(date +%s); python3 -I sh.py $n 40 'nuubos-emuctl quit; for i in $(seq 200); do nuubos-emuctl status | grep -q ^state=idle && break; sleep .2; done' >/dev/null & w=$!
for i in 11 12 13 14 15 16 17 18 19 20 21 22; do kill -0 $w 2>/dev/null && s=closing || s=idle; p $i-$s; sleep 1; done; wait
magick montage "${f[@]}" -rotate 180 -tile 5x -geometry 270x+3+3 $n-late.png
