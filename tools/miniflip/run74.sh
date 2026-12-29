#!/bin/bash
# run74.sh [cases] : cards + small system side by side (d direct, b U-Boot, f Flip flash and screen); prints the results
cd ~/nuubos-diag/miniflip; C="${*:-b f}"
D(){ docker run --rm --cpus 6 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 "$@"; }
D bash -c 'bash /w/build/mkboot74.sh; bash /w/build/mkbootf.sh' >/dev/null
./rootfs/mkcard.sh build/sd-sysd.img build/boot3.img >/dev/null 2>&1; cp build/sd-sysd.img build/sd-sysb.img; ./rootfs/mkcard.sh build/sd-sysf.img build/boot3.img build/uImageF >/dev/null 2>&1
cp build/nor-good.bin build/run-sysb.bin; cp build/nor-flip.bin build/run-sysf.bin
D bash -c "cd /w; for c in $C; do ./sys74.sh \$c & done; wait"
for n in $C; do echo "##### $n"; tr -d '\r' < build/s-sys$n.log | grep -aE "^T |panic|Oops|cut here|Power down|BUG|WARNING: [a-z]" | cut -c1-260; magick build/screen-$n.ppm build/screen-$n.png; done
