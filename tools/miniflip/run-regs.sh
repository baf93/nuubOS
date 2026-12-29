#!/bin/bash
# run-regs.sh NAME SECONDS : as run-until, then prints both CPUs' registers
cd /w/build; rm -f s-$1.log
( for i in $(seq 1 $(($2*2))); do sleep .5; grep -aq "Kernel panic" s-$1.log 2>/dev/null && break; done; for k in 1 2 3; do echo "info registers -a"; sleep .3; done; echo quit ) |
 qemu/qemu-system-arm -M miyoomini-plus -display none -audio none -serial file:s-$1.log -monitor stdio -d unimp,guest_errors -D q-$1.log -drive if=mtd,format=raw,file=run-$1.bin -drive if=sd,format=raw,file=sd-$1.img > m-$1.log 2>&1
