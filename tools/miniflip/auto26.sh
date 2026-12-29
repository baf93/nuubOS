#!/bin/bash
# auto.sh STEP SECONDS UNTIL [card] : in the container; one start with flash auto-STEP.bin, until the text or the time
cd /w/build26; L=s-auto-$1.log; rm -f $L; A=(); [ -n "$4" ] && A=(-drive if=sd,format=raw,file=$4)
( for i in $(seq $(( $2*2 ))); do sleep .5; grep -aqE "$3" $L 2>/dev/null && { sleep 1; break; }; done; echo quit ) |
 timeout $(( $2+5 )) qemu/qemu-system-arm -M miyoomini-plus -drive if=mtd,format=raw,file=auto-$1.bin "${A[@]}" -display none -audio none -serial file:$L -monitor stdio >/dev/null 2>&1
