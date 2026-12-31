#!/bin/bash
# GO=1: they run already. round.sh : the built image into the test cards m, x, y (their games and data stay), then lowmem.sh's three parts together
cd ~/nuubos-diag/miniflip/full; I=/home/baf/Projects/nuubOS-miniflip/output/miniflip/images/rootfs.ext2
[ "$GO" ] || [ "$(docker ps --format '{{.Names}}' | grep -cE '^(nbfull-|nuubos-miniflip$)')" = 0 ] || { echo "something runs"; exit 1; }
[ "$GO" ] || {
dd if=$I of=m.img bs=4M oflag=seek_bytes seek=68157440 conv=notrunc status=none
cmp -n $(stat -L -c %s $I) $I <(tail -c +68157441 m.img) || exit 1
for v in x y; do cp --reflink=always m.img $v.img; done; }
one() { v=$1; [ "$GO" ] || systemd-run -q --user --unit=nbfull-$v --collect bash $PWD/run.sh $v 1500; sleep 5; bash up.sh $v 600 | grep 'Home up' || { echo "$v did not start"; return; }
 python3 -I sh.py $v 90 'nuubos-systemctl activity; mkdir -p /tmp/g; [ -d /tmp/g/psx ] || mount -o ro -t ext4 /dev/mmcblk0p5 /tmp/g; mount --bind /tmp/g/psx /userdata/roms/psx; mkdir -p /userdata/roms/sega32x; mount --bind /tmp/g/x32 /userdata/roms/sega32x; nuubos-libraryctl scan; sleep 3; for i in $(seq 30); do nuubos-libraryctl status | grep -q scanning=0 && break; sleep 2; done; nuubos-syncctl disable' >/dev/null
 bash lowmem.sh $v $2 esc > $v-low.txt 2>&1; echo "== $v $2"; grep -E '^(--|ERR|state=|still|oom|cma|M MemA|[0-9]+ exit)' $v-low.txt; }
one m state & one x switch & one y turns & wait; magick m-low.png x-low.png -append s-low.png; echo end
