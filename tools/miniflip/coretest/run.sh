#!/bin/bash
# run.sh TAG GAME FRAMES EVERY [LOWMEM=1] : the ARM core built for the Mini Flip, on the PC, without RetroArch
cd ~/nuubos-diag/miniflip; T=$1; T2=$(mktemp -d coretest/save/XXXX)
exec docker run --rm --name ct-$T -u $(id -u):$(id -g) -v "$PWD":/w -v /home/baf/Projects/nuubOS-miniflip/output/miniflip/target:/t:ro ${5:+-e $5} miniflip-dev:1 bash -c "cd /w/coretest && timeout 100 /w/build/qemu-user/qemu-arm -L /t ./runcore ${CORE:-/t/usr/lib/libretro/fbneo_libretro.so} games/$2.zip sys ${T2#coretest/} out/$T $3 $4"
