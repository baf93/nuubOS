#!/bin/bash
# run.sh NAME SECONDS [extra kernel arguments]: the built image on the emulated Flip (kernel started directly);
# serial on full/NAME.sock and NAME.log, monitor on NAME.mon, pictures every 10 s
D=flip; F="-e MINIFLIP=1"; [ "$PLUS" ] && { D=plus; F=; } # PLUS=1: the Mini Plus
cd ~/nuubos-diag/miniflip; N=$1; S=$2; shift 2; I=/home/baf/Projects/nuubOS-miniflip/output/miniflip/images
[ -e full/$N.img ] || { cp --reflink=always $I/nuubOS-miyoo-mini.img full/$N.img; truncate -s 4G full/$N.img; }
cp $I/zImage $I/mstar-infinity2m-ssd202d-miyoo-mini-$D.dtb full/; cp stock/nor.bin full/$N.nor; rm -f full/$N.log full/$N.sock full/$N.mon full/$N-*.ppm
A="$(sed 's/quiet loglevel=3//' $I/nuubos/cmdline) root=/dev/mmcblk0p2 console=ttyS0,115200 loglevel=6 $*"
docker run --rm --name nbfull-$N --cpus 4 -e D=$D $F -u $(id -u):$(id -g) -e HOME=/tmp -e A="$A" -e N=$N -e S=$S -v "$PWD":/w miniflip-dev:1 bash -c 'cd /w/full
timeout $S /w/build/qemu/qemu-system-arm -M miyoomini-plus -kernel zImage -dtb mstar-infinity2m-ssd202d-miyoo-mini-$D.dtb -append "$A" -drive if=mtd,format=raw,file=$N.nor -drive if=sd,format=raw,file=$N.img -display none -audio none -chardev socket,id=s,path=$N.sock,server=on,wait=off,logfile=$N.log -serial chardev:s -monitor unix:$N.mon,server=on,wait=off > $N.out 2>&1'
