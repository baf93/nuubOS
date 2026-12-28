#!/bin/bash
# stockcard.sh : card for the official system with the first-day script (fast = short waits)
cd ~/nuubos-diag/miniflip/stock; rm -f card-show.img; truncate -s 256M card-show.img; echo 'start=2048, type=c' | sfdisk -q card-show.img
mkfs.vfat -F 32 --offset 2048 card-show.img $((255*1024)) >/dev/null; mcopy -s -i card-show.img@@1M ../firstday/.tmp_update ::
