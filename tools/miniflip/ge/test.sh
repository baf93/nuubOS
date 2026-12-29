#!/bin/bash
# test.sh : the 2D engine test in the small system, pictures in ge/out
cd ~/nuubos-diag/miniflip
docker run --rm --name gemk -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c 'cd /w/ge && arm-linux-gnueabihf-gcc -O2 -mfpu=neon-vfpv4 -Wall -Wextra -static -I/w/ge -I/w/src/linux-74/include/uapi -idirafter /w/src/linux-74/include/uapi -o getest getest.c && arm-linux-gnueabihf-strip getest' || exit 1
./rootfs/mkcard.sh build/sd-ge.img build/boot3.img build/uImage74 >/dev/null 2>&1
docker run --rm --name geq --cpus 3 -e MINIFLIP=1 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c '
cd /w/build; L=s-ge.log; rm -f $L; D=linux-74/arch/arm/boot
( for i in $(seq 230); do sleep .5; grep -aqE "Kernel panic|T END" $L 2>/dev/null && break; done; echo quit ) |
timeout 120 qemu/qemu-system-arm -M miyoomini-plus -kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-flip.dtb -append "console=ttyS0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5 test=ge" -drive if=sd,format=raw,file=sd-ge.img -display none -audio none -serial file:$L -monitor stdio > m-ge.log 2>&1'
tr -d '\r' < build/s-ge.log | grep -aE '^GE|T (PASS|FAIL|END)|mstar-ge|panic|Oops|WARNING'
rm -rf ge/out; mkdir ge/out; mcopy -n -i build/sd-ge.img@@1M '::ge/*' ge/out/
