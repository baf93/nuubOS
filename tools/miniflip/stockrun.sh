#!/bin/bash
# stockrun.sh SECONDS UNTIL : in the container; the official system (stock/nor.bin copy) with stock/card.img
cd /w/${D:-stock}; L=serial.log; rm -f $L; cp ${NOR:-/w/stock/nor.bin} nor-run.bin
[ -n "$U" ] && { cp /w/build/usbstick.img usb.img; X="-drive if=none,id=u,format=raw,file=usb.img -device usb-storage,drive=u"; }
( for i in $(seq $(( $1*2 ))); do sleep .5; grep -aqE "$2" $L 2>/dev/null && { sleep 6; break; }; if grep -aq "NBCHECK keys.$" $L 2>/dev/null && ! grep -aq "NBCHECK keys done" $L; then for k in a up l h; do echo "sendkey $k 700"; sleep .9; done; fi; 
  c=$(grep -ac "T LID" $L 2>/dev/null); [ "${c:-0}" -gt "${d:-0}" ] && { d=$c; echo "sendkey l 5000"; }
  [ -z "$p" ] && grep -aq "T PWR" $L 2>/dev/null && { p=1; sleep 5; echo "sendkey f12 500"; }
  if [ -n "$U" ]; then grep -aq "T HP" $L 2>/dev/null && [ -z "$h" ] && { h=1; echo "sendkey h 3500"; }; grep -aq "T READY" $L 2>/dev/null && echo "sendkey a 300"; fi
 done; echo "screendump screen.ppm"; sleep 1; echo quit ) |
 timeout $(( $1+8 )) /w/build/qemu/qemu-system-arm -M miyoomini-plus -drive if=mtd,format=raw,file=nor-run.bin -drive if=sd,format=raw,file=card.img $X -display none -audio none -serial file:$L -monitor stdio > mon.log 2>&1
