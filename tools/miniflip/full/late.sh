#!/bin/bash
# late.sh NAME reboot|poweroff : the finalize and /sbin scripts of the tree on a running console, Home frozen so that its picture never comes
cd ~/nuubos-diag/miniflip/full; n=$1; O=~/Projects/nuubOS-miniflip/board/nuubos/common/rootfs-overlay
bash put.sh $n $O/usr/sbin/nuubos-lifecycle-finalize /tmp/fin; bash put.sh $n $O/sbin/$2 /tmp/$2
python3 -I sh.py $n 8 "chmod +x /tmp/fin /tmp/$2; mount --bind /tmp/fin /usr/sbin/nuubos-lifecycle-finalize; mount --bind /tmp/$2 /sbin/$2; rm -f /run/nuubos/leaving-shown; killall -STOP nuubui-home; cat /proc/uptime" | tail -3
w=restart; [ $2 = poweroff ] && w=poweroff; l=$(wc -c < $n.log); s=$(date +%s)
python3 -I sh.py $n 4 "(setsid nuubos-systemctl $w >/dev/null 2>&1 &)" >/dev/null
for i in $(seq 60); do sleep 1; tail -c +$l $n.log | tr -d '\r' | grep -aqE 'Saving 256 bits|NBSTART|Power down|Restarting' && { echo "leaving after $(($(date +%s)-s)) s"; break; }; done; sleep 15
tail -c +$l $n.log | tr -d '\r' | tail -8 | cut -c1-150; docker ps --format '{{.Names}}' | grep nbfull-$n || echo "machine off"
