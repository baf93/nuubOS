#!/bin/bash
# meas74.sh : the measuring script, short times, two starts: the second one finds a step cut short
cd ~/nuubos-diag/miniflip; ./rootfs/mkcard.sh build/sd-meas.img build/boot3.img build/uImage74 >/dev/null 2>&1
one() { docker run --rm --name meas --cpus 3 -e MINIFLIP=1 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c '
cd /w/build; L=s-meas.log; rm -f $L; D=linux-74/arch/arm/boot
( for i in $(seq 640); do sleep .5; grep -aqE "Kernel panic|T END" $L 2>/dev/null && break; done; echo quit ) |
timeout 330 qemu/qemu-system-arm -M miyoomini-plus -kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-flip.dtb -append "console=ttyS0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5 no_console_suspend test=measure fast" -drive if=sd,format=raw,file=sd-meas.img -display none -audio none -serial file:$L -monitor stdio > m-meas.log 2>&1'; }
[ "$1" = hung ] && { printf 'inizio sonni-livello1\n' > build/stato.txt; mmd -i build/sd-meas.img@@1M ::misure; mcopy -i build/sd-meas.img@@1M build/stato.txt ::misure/; }
one; rm -rf build/misure; mkdir build/misure; mcopy -s -n -i build/sd-meas.img@@1M ::misure build/misure/; cat build/misure/misure/{diario.txt,stato.txt,misure.csv}
