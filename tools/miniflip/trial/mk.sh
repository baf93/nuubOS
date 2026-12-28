#!/bin/bash
# mk.sh : card with the trial start (p1) and the small system (p2)
cd ~/nuubos-diag/miniflip; cp build/sd-sysf.img trial/run/card.img; I=trial/run/card.img@@1M
printf 'console=ttyS0,115200 root=/dev/mmcblk0p2 rootfstype=ext4 rootwait rw init=/init panic=5\0' | tr -d '\0' > trial/card/nuubos/cmdline
mdel -i $I ::miyoo285_fw.img ::nuubos.img; mcopy -s -i $I trial/card/.tmp_update trial/card/nuubos ::
