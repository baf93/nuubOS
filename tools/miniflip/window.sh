#!/bin/bash
# window.sh [stock|menu|trial|nuubos] : opens the emulated Mini Flip in a window of the PC; works on copies
W=${1:-stock}; R=~/nuubos-diag/miniflip; mkdir -p $R/win; cd $R/win
if [ $W != nuubos ]; then I=card-show.img; [ $W = menu ] && I=card-menu.img; [ $W = trial ] && I=card-trial.img; cp $R/stock/nor.bin nor-$W.bin; cp --reflink=auto $R/stock/$I card-$W.img
else cp $R/build/nor-flip.bin nor-$W.bin; cp --reflink=auto $R/build/sd-sysf.img card-$W.img; fi
export MINIFLIP=1
exec $R/build/qemu-win/qemu-system-arm -name "Mini Flip ($W)" -M miyoomini-plus -drive if=mtd,format=raw,file=nor-$W.bin -drive if=sd,format=raw,file=card-$W.img -no-shutdown -display sdl -audio none -serial file:$W.log -monitor unix:$W.sock,server,nowait
