#!/bin/bash
# test.sh : giorno.sh in the emulator, short times; first start with a step cut short; results read from the card
cd ~/nuubos-diag/miniflip; ./rootfs/mkcard.sh build/sd-giorno.img build/boot3.img build/uImage74 >/dev/null 2>&1; I=build/sd-giorno.img@@1M
printf 'inizio cuffie\n' > giorno/stato.txt; mmd -i $I ::prova; mcopy -i $I giorno/stato.txt ::prova/
docker run --rm --name giorno --cpus 3 -e MINIFLIP=1 -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c '
cd /w/build; cp usbstick.img usb-g.img; L=s-giorno.log; rm -f $L screen-giorno.ppm screen-foto.ppm; D=linux-74/arch/arm/boot
( for i in $(seq 440); do sleep .25; grep -aqE "Kernel panic|T END" $L 2>/dev/null && break
  c=$(grep -ac "T LID" $L 2>/dev/null); [ "${c:-0}" -gt "${d:-0}" ] && { d=$c; echo "sendkey l 3500"; }
  k=$(grep -ac "^  premi" $L 2>/dev/null); [ "${k:-0}" -gt "${j:-0}" ] && { j=$k; x=$(echo "up down left right a b x y q o w p shift_r ret esc - - f12" | cut -d" " -f$k); [ "$x" = - ] || echo "sendkey $x 150"; }
  [ -z "$q" ] && grep -aq "un rettangolo" $L 2>/dev/null && { q=1; sleep 1.5; echo "screendump screen-foto.ppm"; }
  [ -z "$p" ] && grep -aq "T PWR" $L 2>/dev/null && { p=1; sleep 5; echo "sendkey f12 500"; }; done; echo "screendump screen-giorno.ppm"; sleep 1; echo quit ) |
timeout 115 qemu/qemu-system-arm -M miyoomini-plus -kernel $D/zImage -dtb $D/dts/sigmastar/mstar-infinity2m-ssd202d-miyoo-mini-flip.dtb -append "console=tty1 console=ttyS0,115200 fbcon=rotate:2,font:TER16x32 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5 no_console_suspend test=giorno fast" -drive if=sd,format=raw,file=sd-giorno.img -drive if=none,id=u,format=raw,file=usb-g.img -device usb-storage,drive=u -display none -audio none -serial file:$L -monitor stdio > m-giorno.log 2>&1'
magick build/screen-foto.ppm build/screen-giorno.ppm +append build/giorno.png
rm -rf build/prova; mcopy -s -n -i $I ::prova build/; grep -E "premi|dormito|ERRORE|NON|luce" build/prova/diario.txt; grep ^fine build/prova/stato.txt
