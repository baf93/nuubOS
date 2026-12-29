#!/bin/bash
# inject.sh NAME PART_MIB SRC... : after a clean power off, replaces /ota on a system slot of NAME.img (65 = a, 2242 = b)
cd ~/nuubos-diag/miniflip/full/ota; n=$1; at=$2; shift 2
dd if=../$n.img of=p.tmp bs=1M skip=$at count=2048 status=none; /sbin/e2fsck -fp p.tmp | tail -1
{ for k in "$@"; do for f in payload manifest manifest.sig; do echo "rm /ota/$k/$f"; done; echo "mkdir /ota"; echo "mkdir /ota/$k"; for f in payload manifest manifest.sig; do echo "write $k/$f /ota/$k/$f"; done; done
  echo "rm /ota/try.sh"; echo "write try.sh /ota/try.sh"; echo "rm /ota/updatectl"; echo "write updatectl /ota/updatectl"; echo "sif /ota/updatectl mode 0100755"; } > inj
/sbin/debugfs -w -f inj p.tmp >/dev/null 2>&1; /sbin/e2fsck -fy p.tmp | tail -4; /sbin/debugfs -R "ls -l /ota/$1" p.tmp 2>/dev/null
dd if=p.tmp of=../$n.img bs=1M seek=$at conv=notrunc status=none; rm p.tmp
