#!/bin/bash
# afterquit.sh NAME : the first press of the power key after a game was closed; what is on the screen if it does not sleep
cd ~/nuubos-diag/miniflip/full; n=$1; k() { python3 -I sh.py $n .2 "@sendkey f12 300" >/dev/null; }; c() { grep -c 'refresh on' $n.out; }
python3 -I sh.py $n 6 'nuubos-emuctl launch abbd5b2093b141ac new; ls -la /run/nuubos/input; pidof nuubos-quick-menu nuubui-home' | tail -6; sleep 25
python3 -I sh.py $n 6 'nuubos-emuctl quit' >/dev/null; for i in $(seq 12); do python3 -I sh.py $n 4 'nuubos-emuctl status' | grep -qa '^state=idle' && break; sleep 1; done; sleep ${2:-2}
o=$(c); k; for i in $(seq 20); do [ $(c) -gt $o ] && { echo "sleeps"; sleep 1; k; exit; }; sleep .5; done; echo "NOT asleep"
python3 -I sh.py $n .8 "@screendump $n-aq.ppm" >/dev/null; magick $n-aq.ppm -rotate 180 -resize 400x $n-aq.png
python3 -I sh.py $n 8 'ls -la /run/nuubos/input; for f in /run/nuubos/*quick* /run/nuubos/*action*; do echo "$f $(ls -l $f)"; done; tail -n 5 /run/nuubos/quick-menu-actions.log' | tail -14
