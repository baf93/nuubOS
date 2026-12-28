#!/bin/bash
# t74.sh : boots 7.4 twice side by side, directly and through the Flip's real U-Boot from the card
cd ~/nuubos-diag/miniflip
R="docker run --rm --cpus 7 -u $(id -u):$(id -g) -e HOME=/tmp -v $PWD:/w miniflip-dev:1"
$R bash /w/build/mkboot74.sh | tail -1
./prep.sh b74 nor-good.bin boot2.img; mcopy -o -i build/sd-b74.img@@1M build/uImage74 ::nuubos.img
cp build/sd-b74.img build/sd-d74.img
$R bash -c 'cd /w; cp build/nor-good.bin build/run-d74.bin
D=linux-74/arch/arm/boot; ./run-until.sh s-d74.log 80 -kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-plus.dtb -append "console=ttyS0,115200 panic=5" -drive if=sd,format=raw,file=sd-d74.img &
./run-until.sh s-b74.log 80 -drive if=mtd,format=raw,file=run-b74.bin -drive if=sd,format=raw,file=sd-b74.img & wait'
for n in d74 b74; do echo "##### $n"; tr -d '\r' < build/s-$n.log | grep -aiE "Linux version|smp: Brought|dsi|panel|mstar-drm|fb0|backlight|mmcblk0|axp|panic|WARNING|BUG|Oops|cut here" | cut -c1-150 | head -40; done
