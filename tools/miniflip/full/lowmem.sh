#!/bin/bash
# lowmem.sh NAME PART MENUKEY : system functions with the memory nearly full, one part per virtual console (they run together):
#  state   Tekken 3: save, Quick Menu over it, load   switch  32X -> Tekken 3 -> NES -> Tekken 3 resumed   turns  opens and closes games, eight times
cd ~/nuubos-diag/miniflip/full; n=$1; part=$2; K=$3; f=(); T=a4a1ed730ab08953; X=ff1f038ad96ce092; N=abbd5b2093b141ac
pic() { python3 -I sh.py $n .8 "@screendump $n-p-$1.ppm" >/dev/null; f+=(-label "$1" $n-p-$1.ppm); }
g() { python3 -I sh.py $n ${2:-10} "$1" | tr -d '\r' | grep -aE '^(OK|ERR|state=|cma_|Cma|oom_kill |M |[0-9]+ exit=)' | grep -v root@; }
mem() { echo "-- $1"; g 'nuubos-emuctl status | grep -E "^state="; for p in $(pidof retroarch nuubui-home); do echo "M $(cat /proc/$p/comm) $(grep -E "VmRSS|VmSwap" /proc/$p/status | tr -s "\n\t " " ")"; done; echo "M $(grep -E "MemAvail|SwapFree|CmaFree" /proc/meminfo | tr -s "\n " " ")"; grep -E "oom_kill |cma_alloc" /proc/vmstat; cat /run/nuubos/ui-crashes' 10; }
quit() { g 'nuubos-emuctl quit' 15; for i in 1 2 3 4 5 6 7 8 9; do python3 -I sh.py $n 3 'nuubos-emuctl status' | grep -qa '^state=idle' && return; sleep 1; done; echo "still not idle"; }
run() { g "nuubos-systemctl activity; nuubos-emuctl launch $1 $2" 8; }
key() { python3 -I sh.py $n .2 "@sendkey $K 200" >/dev/null; }
case $part in
state) run $T new; sleep 60; pic tekken; mem tekken; g 'nuubos-emuctl save' 20; sleep 5; pic saved; key; sleep 10; pic menu; mem menu; key; sleep 6; pic closed; g 'nuubos-emuctl load' 20; sleep 5; pic loaded; mem loaded; quit; sleep 5; pic home; mem home;;
switch) run $X new; sleep 30; pic 32x; mem 32x; quit; run $T new; sleep 60; pic tekken; mem tekken; quit; run $N new; sleep 25; pic nes; mem nes; quit; run $T resume; sleep 60; pic back; mem back; quit; sleep 5; pic home; mem home;;
turns) for i in 1 2 3 4 5 6 7 8; do [ $((i%2)) = 1 ] && id=$T || id=$X; run $id new; sleep 20; mem "turn $i" | grep -E 'ERR|state=|exit=|fail'; quit; done; sleep 5; pic home; mem home;;
esac
magick montage "${f[@]}" -rotate 180 -tile 4x -geometry 340x+4+4 $n-low.png; echo end
