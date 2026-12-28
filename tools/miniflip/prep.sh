#!/bin/bash
# prep.sh NAME NOR IMG|none : flash copy and card (MBR + FAT32) of one case (on the PC)
cd ~/nuubos-diag/miniflip/build; cp $2 run-$1.bin; rm -f sd-$1.img s-$1.log
[ "$3" = none ] || { truncate -s 64M sd-$1.img; echo 'start=2048, type=c' | sfdisk -q sd-$1.img; mkfs.vfat -F 32 --offset 2048 sd-$1.img $((63*1024)) >/dev/null; mcopy -i sd-$1.img@@1M $3 ::miyoo285_fw.img; }
