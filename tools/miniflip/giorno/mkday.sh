#!/bin/bash
# mkday.sh : what goes on the card the first day, in primo-giorno/ (after boot/mk.sh: kernel, modules and start files come from there)
cd ~/nuubos-diag/miniflip; D=primo-giorno; mkdir -p $D
rm -rf $D/1-lettura; mkdir $D/1-lettura; cp -r firstday/.tmp_update $D/1-lettura/; rm -f $D/1-lettura/.tmp_update/fast
cp boot/base.img $D/2-prove.img; I=$D/2-prove.img@@1M
echo 'console=tty1 fbcon=rotate:2,font:TER16x32 rootfstype=ext4 rootwait rw panic=30 init=/init test=giorno' > $D/cmdline; mcopy -o -i $I $D/cmdline ::nuubos/cmdline; rm $D/cmdline
( cd $D; find . -type f ! -name SHA256SUMS ! -name '*.md' | sort | xargs sha256sum > SHA256SUMS ); mdir -/ -b -i $I; ls -la $D
