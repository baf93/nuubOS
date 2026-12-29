#!/bin/bash
# mkcard.sh OUT SCRIPT [KERNEL] : card with FAT32 (p1: script image + kernel) and ext4 (p2: small system); on the PC, no root needed
cd ~/nuubos-diag/miniflip; exec 9>rootfs/.lock; flock 9; R=rootfs/root; rm -rf $R; mkdir -p $R/{bin,sbin,dev,proc,sys,tmp,mnt}
cp rootfs/src/busybox-1.38.0/busybox $R/bin/; cp rootfs/init $R/init; cp rootfs/misure.sh giorno/giorno.sh $R/; for x in boot/nbkexec ge/getest giorno/prove; do [ ! -f $x ] || cp $x $R/bin/; done; chmod 755 $R/init
cp ${WIFI_POWER:-$HOME/Projects/nuubOS-miniflip/board/nuubos/platform/miniflip/rootfs-overlay/usr/lib/nuubos/wifi-power} $R/bin/; mkdir -p $R/run
for a in awk readlink basename sh mount umount cat echo grep cut tail head tr ls dd cp cmp rm sync mkdir touch uname mkswap swapon timeout wc sleep sed dmesg sort uniq i2cget hwclock md5sum date printf devmem mv rmdir touch od seq tee usleep clear sort; do ln -sf busybox $R/bin/$a; done; ln -sf ../bin/busybox $R/sbin/poweroff
python3 -I - <<'P'
import struct,os
c=[0xFFFF,0xFFE0,0x07FF,0x07E0,0xF81F,0xF800,0x001F,0x2104]
for w,h in((640,480),(752,560)):
    row=b"".join(struct.pack("<H",c[x*8//w]) for x in range(w))
    open(os.path.expanduser(f"~/nuubos-diag/miniflip/rootfs/root/screen-{w}.raw"),"wb").write(row*(h//2)+(struct.pack('<H',0xF800)*(w//4)+struct.pack('<H',0)*(w-w//4))*(h-h//2))
    d=open(os.path.expanduser(f"~/nuubos-diag/miniflip/rootfs/root/screen-{w}.raw"),"rb").read()
    if w==752:
        import array; a=array.array("H",d); a.reverse(); open(os.path.expanduser("~/nuubos-diag/miniflip/rootfs/root/screen-752-180.raw"),"wb").write(a.tobytes())
P
rm -f rootfs/p2.img; mkfs.ext4 -q -d $R -E root_owner=0:0 rootfs/p2.img 24M
rm -f $1; truncate -s 128M $1; printf 'start=2048,size=131072,type=c\nstart=133120,size=49152,type=83\n' | sfdisk -q $1
mkfs.vfat -F 32 --offset 2048 $1 65536 >/dev/null; dd if=rootfs/p2.img of=$1 bs=512 seek=133120 conv=notrunc status=none
mcopy -i $1@@1M $2 ::miyoo285_fw.img; mcopy -i $1@@1M ${3:-build/uImage74} ::nuubos.img; mdir -b -i $1@@1M
