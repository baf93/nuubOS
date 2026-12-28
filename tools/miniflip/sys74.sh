#!/bin/bash
# sys74.sh d|b : in the container; starts the small system (d directly, b through U-Boot), takes the screen, presses A
cd /w/build; n=$1; cp usbstick.img usb-$n.img; L=s-sys$n.log; rm -f $L screen-$n.ppm; D=linux-74/arch/arm/boot
A="console=ttyS0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5"
if [ $n = d ]; then K=(-kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-plus.dtb -append "$A"); else K=(-drive if=mtd,format=raw,file=run-sys$n.bin); fi
( for i in $(seq 1 200); do sleep .5; grep -aqE "Kernel panic|T END" $L 2>/dev/null && break
  if [ -z "$s" ] && grep -aq "T READY" $L 2>/dev/null; then s=1; sleep 1; echo "screendump screen-$n.ppm"; sleep .5; fi
  if [ -z "$h" ] && grep -aq "T HP" $L 2>/dev/null; then h=1; echo "sendkey h 3500"; fi
  [ -n "$s" ] && echo "sendkey a 300"; done; sleep 1; echo quit ) |
 timeout 105 qemu/qemu-system-arm -M miyoomini-plus "${K[@]}" -drive if=sd,format=raw,file=sd-sys$n.img -drive if=none,id=u,format=raw,file=usb-$n.img -device usb-storage,drive=u -display none -audio none -serial file:$L -monitor stdio > m-sys$n.log 2>&1
