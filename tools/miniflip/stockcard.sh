#!/bin/bash
# stockcard.sh : card for the official system with the first-day script (fast = short waits)
cd ~/nuubos-diag/miniflip/stock; rm -f card.img; truncate -s 256M card.img; echo 'start=2048, type=c' | sfdisk -q card.img
mkfs.vfat -F 32 --offset 2048 card.img $((255*1024)) >/dev/null; mcopy -s -i card.img@@1M ../firstday/.tmp_update ::
