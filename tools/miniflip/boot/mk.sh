#!/bin/bash
# mk.sh : builds the modules and nbkexec, makes boot/card.img (needs build/zImage of our kernel with the Flip's device tree = the one of the trial)
cd ~/nuubos-diag/miniflip; W=~/Projects/nuubOS-miniflip; mkdir -p boot/card/nuubos/a; cp $W/board/nuubos/platform/miniflip/rootfs-overlay/usr/share/nuubos/card/nuubos/* boot/card/nuubos/; cp $W/package/nuubos/nuubos-kexec/src/nuubos-kexec.c boot/nbkexec.c; docker run --rm --name nbmk --cpus 4 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c 'set -e
/w/trial/vk.sh M=/w/trial/mod modules >/w/boot/mk.log 2>&1; /w/trial/vk.sh M=/w/boot/mod modules >>/w/boot/mk.log 2>&1
arm-linux-gnueabihf-strip -g /w/trial/mod/nbjump.ko -o /w/boot/card/nuubos/nbjump.ko; arm-linux-gnueabihf-strip -g /w/boot/mod/nuubos.ko -o /w/boot/card/boot/nuubos.ko
arm-linux-gnueabihf-gcc -O2 -Wall -static -o /w/boot/nbkexec /w/boot/nbkexec.c; arm-linux-gnueabihf-strip /w/boot/nbkexec; ls -l /w/boot/nbkexec /w/boot/card/*/*.ko
D=/w/build/linux-74/arch/arm/boot; cp $D/zImage $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-flip.dtb /w/boot/card/nuubos/a/' || { tail -15 boot/mk.log; exit 1; }
cp build/card-busybox/busybox boot/card/nuubos/
./rootfs/mkcard.sh boot/base.img build/boot3.img build/uImage74 >/dev/null 2>&1; I=boot/base.img@@1M
mdel -i $I ::miyoo285_fw.img ::nuubos.img; mcopy -s -i $I boot/card/boot boot/card/nuubos ::; mdir -/ -b -i $I
