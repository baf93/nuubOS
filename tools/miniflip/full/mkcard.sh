#!/bin/bash
# mkcard.sh IMAGE OUT : a copy of the built image that measures by itself at every start (measure.sh), for day one
D="$(cd "$(dirname "$0")" && pwd)"; T=$(mktemp -d); trap 'rm -rf "${T:?}"' EXIT
cp --reflink=auto "$1" "$2" || exit 1
dd if="$2" of=$T/p2 bs=1M skip=65 count=2048 status=none
cat > $T/cmds <<C
cd /usr/sbin
write $D/measure.sh measure.sh
cd /etc/init.d
write $D/S99measure S99measure
sif S99measure mode 0100755
C
/sbin/debugfs -w -f $T/cmds $T/p2 2>&1 | grep -v '^debugfs\|^Alloc'
/sbin/e2fsck -fp $T/p2 | tail -1; dd if=$T/p2 of="$2" bs=1M seek=65 conv=notrunc status=none; ls -la "$2"
