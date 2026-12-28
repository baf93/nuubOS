#!/bin/bash
# run-until.sh LOG SECONDS qemu-args... : ends at a kernel panic or after SECONDS
cd /w/build; L=$1; T=$2; shift 2; rm -f $L
qemu/qemu-system-arm -M miyoomini-plus -display none -audio none -serial file:$L -monitor none "$@" 2>$L.err & p=$!
for i in $(seq 1 $((T*2))); do sleep .5; grep -aqE "Kernel panic|Rebooting in" $L && { sleep .5; break; }; done; kill $p 2>/dev/null
