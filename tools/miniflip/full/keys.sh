#!/bin/bash
# keys.sh NAME WAIT KEY... : presses the keys, a picture after each (upright), all in NAME-k.png
cd ~/nuubos-diag/miniflip/full; n=$1; w=$2; shift 2; i=0; f=()
for k in "$@"; do i=$((i+1)); python3 -I sh.py $n .2 "@sendkey $k 250" >/dev/null; sleep $w; python3 -I sh.py $n .6 "@screendump $n-k$i.ppm" >/dev/null; f+=($n-k$i.ppm); done
magick montage "${f[@]}" -rotate 180 -tile 3x -geometry 500x+4+4 $n-k.png
