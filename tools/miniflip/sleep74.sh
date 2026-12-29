#!/bin/bash
# [LV=0|1|2] sleep74.sh [freeze|mem] : our kernel started directly with the Flip's device tree; closes and opens the lid twice
cd ~/nuubos-diag/miniflip; st=${1:-freeze}; LV=${LV:-0}; n=$st$LV
./rootfs/mkcard.sh build/sd-sleep-$n.img build/boot3.img build/uImage74 >/dev/null 2>&1
docker run --rm --name slp-$n --cpus 3 -e st=$st -e n=$n -e LV=$LV -e X="$X" -e MINIFLIP=1 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c '
cd /w/build; cp usbstick.img usb-$n.img; dump() { echo "info version"; for a in 0x1f207000 0x1f207100 0x1f226600 0x1f206700 0x1f2a5000; do echo "xp /64xw $a"; done; }; L=s-sleep-$n.log; rm -f $L screen-sleep-$n.ppm; D=linux-74/arch/arm/boot
( for i in $(seq 210); do sleep .5; grep -aqE "Kernel panic|T END" $L 2>/dev/null && break
  c=$(grep -ac "T LID" $L 2>/dev/null); [ "${c:-0}" -gt "${d:-0}" ] && { d=$c; [ $d = 1 ] && dump; echo "sendkey l 3500"; }
  [ -z "$p" ] && grep -aq "T PWR" $L 2>/dev/null && { p=1; sleep 5; dump; echo "sendkey f12 500"; }
  [ -z "$s" ] && grep -aq "T READY" $L 2>/dev/null && { s=1; sleep 1; dump; echo "screendump screen-sleep-$n.ppm"; }; done; echo quit ) |
timeout 112 qemu/qemu-system-arm -M miyoomini-plus -kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-flip.dtb -append "console=ttyS0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5 no_console_suspend test=sleep sleep=$st pm_ssd20xd.sleep_level=$LV $X" -drive if=sd,format=raw,file=sd-sleep-$n.img -drive if=none,id=u,format=raw,file=usb-$n.img -device usb-storage,drive=u -display none -audio none -serial file:$L -monitor stdio > m-sleep-$n.log 2>&1'
tr -d '\r' < build/s-sleep-$n.log | sed -n '/T START/,$p' | cut -c1-170 | head -${2:-90}
