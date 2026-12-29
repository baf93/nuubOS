#!/bin/bash
# test.sh start|guard|menu|cut : official system with our card in it, what happens at power on
cd ~/nuubos-diag/miniflip; T=$1; D=boot/run-$T; mkdir -p $D; cp boot/base.img $D/card.img; I=$D/card.img@@1M
A='console=ttyS0,115200 rootfstype=ext4 rootwait rw panic=5'; S=120; U='T END'; K=
case $T in
start) printf "$A init=/init test=boot" > $D/cmdline ;;
guard) printf "$A init=/nothing" > $D/cmdline; S=230; U='starts failed' ;;
menu) printf "$A init=/init test=boot" > $D/cmdline; U='MENU held'; K=1 ;;
day) S=75; U=never; cp primo-giorno/2-prove.img $D/card.img ;;	# the first-day card as it is: no serial output, look at screen.ppm
cut) printf "$A init=/init test=boot" > $D/cmdline; head -c 3000000 boot/card/nuubos/a/zImage > $D/zImage; mcopy -o -i $I $D/zImage ::nuubos/a/zImage; U='no system' ;;
esac
[ $T = day ] || mcopy -o -i $I $D/cmdline ::nuubos/cmdline
docker run --rm --name nbboot-$T --cpus 4 -e MINIFLIP=1 -e D=$D -e S=$S -e U="$U" -e K=$K -u $(id -u):$(id -g) -e HOME=/tmp -v "$PWD":/w miniflip-dev:1 bash -c 'cd /w/$D; L=serial.log; rm -f $L; cp /w/stock/nor.bin nor-run.bin; cp /w/build/usbstick.img usb.img
( for i in $(seq $((S*2))); do sleep .5; grep -aqE "$U" $L 2>/dev/null && { sleep 12; break; }; [ -z "$h" ] && grep -aq "T HP" $L 2>/dev/null && { h=1; echo "sendkey h 3500"; }; [ -z "$r" ] && grep -aq "T READY" $L 2>/dev/null && { r=1; echo "sendkey a 300"; }; [ "$K" ] && [ $i = 7 ] && echo "sendkey esc 200000"; done; echo "screendump screen.ppm"; sleep 1; echo quit ) |
timeout $((S+20)) /w/build/qemu/qemu-system-arm -M miyoomini-plus -drive if=mtd,format=raw,file=nor-run.bin -drive if=sd,format=raw,file=card.img -drive if=none,id=u,format=raw,file=usb.img -device usb-storage,drive=u -display none -audio none -serial file:$L -monitor stdio > mon.log 2>&1'
echo "== $T"; tr -d '\r' < $D/serial.log | grep -aE '^NBSTART|T (PASS|FAIL|START|END|INFO tries)|start script|nbjump:|nuubos:|Kernel panic|not syncing|kexec|sdldisplay SDL|audioserver|svrrunned' | cut -c1-140 | head -60
cmp stock/nor.bin $D/nor-run.bin && echo "flash unchanged"; mdir -b -i $I ::nuubos
