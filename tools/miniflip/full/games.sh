#!/bin/bash
# games.sh NAME SECS ID:LABEL... : starts each game, picture and memory, quits; all in NAME-g.png
cd ~/nuubos-diag/miniflip/full; n=$1; w=$2; shift 2; f=()
for g in "$@"; do id=${g%%:*}; l=${g#*:}
python3 -I sh.py $n 4 "nuubos-emuctl launch $id new" | grep -a '^OK\|^ERR\|rror' | head -2
sleep $w; python3 -I sh.py $n .6 "@screendump $n-g-$l.ppm" >/dev/null; f+=(-label $l $n-g-$l.ppm)
echo "== $l"; python3 -I sh.py $n 4 "nuubos-emuctl status | grep -E '^(state|core|game|fps|pid)'; free -k | sed -n 2,3p; grep -E 'VmRSS|VmSwap' /proc/\$(pidof retroarch | cut -d' ' -f1)/status" | grep -aE '^(state|core|game|fps|pid|Mem|Swap|Vm)'
python3 -I sh.py $n 4 "nuubos-emuctl quit" >/dev/null; for i in 1 2 3 4 5 6; do sleep 2; python3 -I sh.py $n 2 "nuubos-emuctl status | head -1" | grep -aq "^state=idle" && break; done; done
magick montage "${f[@]}" -rotate 180 -tile 3x -geometry 500x+4+4 $n-g.png
