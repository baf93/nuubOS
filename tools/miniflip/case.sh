#!/bin/bash
# case.sh NAME NOR [menu] : in the container; ends at the U-Boot prompt or after 40 s
cd /w/build; A=(); [ -f sd-$1.img ] && A=(-drive if=sd,format=raw,file=sd-$1.img)
( for i in $(seq 1 160); do [ "$3" = menu ] && echo "sendkey esc 500"; sleep 0.25; grep -aq 'SigmaStar #' s-$1.log 2>/dev/null && { sleep 1; break; }; done; echo quit ) |
 timeout 45 qemu/qemu-system-arm -M miyoomini-plus -drive if=mtd,format=raw,file=run-$1.bin "${A[@]}" -display none -audio none -serial file:s-$1.log -monitor stdio >m-$1.log 2>&1
{ echo "##### $1"; tr -d '\r' < s-$1.log | grep -aE "bad CRC|esc key|not found|found |to date|Card Detect|Saving|Erasing|^SdUpgradeImage=|^baudrate=|^miyoo_version=|SigmaStar #|Bad dev|Unable|reading|bytes read"
cmp -l $2 run-$1.bin | awk 'NR==1{f=$1}{l=$1}END{if(NR)printf "flash bytes changed: %d, from 0x%x to 0x%x\n",NR,f-1,l-1;else print "flash unchanged"}'; } > r-$1.txt
