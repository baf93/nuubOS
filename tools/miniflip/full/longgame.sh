#!/bin/bash
# longgame.sh NAME ID MINUTES : opens a game from the games partition and follows its loading: every 30 s CPU time, memory, zram, pages swapped, a picture
cd ~/nuubos-diag/miniflip/full; n=$1; for i in $(seq 300); do tr -d '\r' < $n.log 2>/dev/null | grep -a 'root@nuubos' >/dev/null && break; sleep 1; done; sleep 10
python3 -I sh.py $n 10 'mkdir -p /tmp/g; mount -o ro -t ext4 /dev/mmcblk0p5 /tmp/g; mount --bind /tmp/g/psx /userdata/roms/psx; mount --bind /tmp/g/arcade /userdata/roms/arcade; nuubos-libraryctl scan' >/dev/null; sleep 5
python3 -I sh.py $n 8 "nuubos-systemctl activity; nuubos-emuctl launch $2 new" | grep -aE '^(OK|ERR)'
for i in $(seq $(($3*2))); do sleep 24; python3 -I sh.py $n 8 'nuubos-systemctl activity; p=$(pidof retroarch); set -- $(cat /proc/$p/stat); echo "@@ up $(cut -d. -f1 /proc/uptime) cpu u=${14} s=${15} rss=$(awk "/VmRSS/{print \$2}" /proc/$p/status) swap=$(awk "/VmSwap/{print \$2}" /proc/$p/status) zram=$(cut -c1-60 /sys/block/zram0/mm_stat | tr -s " ") out=$(awk "/pswpout/{print \$2}" /proc/vmstat) in=$(awk "/pswpin/{print \$2}" /proc/vmstat)"' | grep -a '^@@'
python3 -I sh.py $n .8 "@screendump $n-long$i.ppm" >/dev/null; magick $n-long$i.ppm -rotate 180 -resize 200x $n-long$i.png; rm $n-long$i.ppm; done
