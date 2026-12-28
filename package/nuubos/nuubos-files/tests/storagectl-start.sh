#!/bin/sh
# Host test of nuubos-storagectl at the start: a card that is in as the console
# starts is not announced, however late it is ready (Home is up before it,
# Discord 2026-12-28), one put in later is; a FAT volume is only read through
# when it was left in use.
here="$(cd "$(dirname "$0")" && pwd)"
SRC="$here/../../../../board/nuubos/common/rootfs-overlay"
T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
fail=0; ck() { eval "$2" || { echo "[FAIL] $1"; fail=1; }; }
B="$T/bin"; D="$T/sys/devices/4022000.mmc/block/mmcblk9"
mkdir -p "$B" "$D/mmcblk9p1" "$D/device" "$T/sys/block" "$T/sys/bus/platform/devices/4022000.mmc/mmc_host" "$T/run/storage" "$T/dev" "$T/media" "$T/state"
echo cid1 > "$D/device/cid"; ln -s "$D" "$T/sys/block/mmcblk9"; : > "$T/mounts"
sed -e "s|/run/nuubos|$T/run|g" -e "s|/state/storage|$T/state|g" -e "s|/sys/|$T/sys/|g" -e "s|/dev/\"\\\$1\"|&|" \
    -e "s|\"/dev/\\\$|\"$T/dev/\$|g" -e "s|/media/sd2|$T/media/sd2|g" -e "s|/proc/mounts|$T/mounts|g" \
    -e "s|/usr/share/nuubos/systems.conf|$here/../../nuubos-library/src/systems.conf|" -e "s|/usr/sbin/|$T/none/|g" -e "s|/usr/lib/nuubos/|$SRC/usr/lib/nuubos/|g" "$SRC/usr/sbin/nuubos-storagectl" > "$T/ctl"
fake() { printf '#!/bin/sh\n%s\n' "$2" > "$B/$1"; chmod +x "$B/$1"; }
fake nuubos-notifyctl "echo \"\$*\" >> $T/toasts"
fake nuubos-libraryctl "echo \"\$1 \$(grep SD2_STATE $T/run/storage/sd2.status)\" >> $T/scans"
fake nuubos-systemctl :; fake nuubos-emuctl :; fake logger :; fake sync :; fake blockdev 'echo 0'
fake flock 'while [ "${1#-}" != "$1" ]; do shift; done; exit 0'
fake blkid 'case "$*" in *TYPE*) echo vfat ;; *) echo CARD ;; esac'
fake fsck.fat "echo run >> $T/fsck; exit 1"
fake mount "echo '$T/dev/mmcblk9p1 $T/media/sd2 vfat rw 0 0' > $T/mounts"
fake umount ": > $T/mounts"
ctl() { PATH="$B:$PATH" sh "$T/ctl" "$@" >/dev/null 2>"$T/err"; }
truncate -s 40M "$T/dev/mmcblk9p1"; mkfs.fat -F 32 "$T/dev/mmcblk9p1" >/dev/null 2>&1 || { echo "SKIP no mkfs.fat"; exit 0; }

: > "$T/run/ui-ready"          # Home is up already
ctl sd2 attach
ck "the card is ready" 'grep -qx SD2_STATE=ready "$T/run/storage/sd2.status"'
ck "not announced at the start" '[ ! -e "$T/toasts" ]'
ck "the library is told once it is ready" '[ "$(cat "$T/scans")" = "scan SD2_STATE=ready" ]'
ck "a clean FAT volume is not read through" '[ ! -e "$T/fsck" ]'
ctl sd2 attach                 # udev's event for the same card
ck "nor by the second event" '[ ! -e "$T/toasts" ]'

ctl hotplug remove mmcblk9     # in the background
for i in 1 2 3 4 5 6 7 8 9 10; do grep -qs removed "$T/toasts" && break; sleep 0.2; done
ck "taken out: told" 'grep -q removed "$T/toasts"'
printf '\001' | dd of="$T/dev/mmcblk9p1" bs=1 seek=65 conv=notrunc 2>/dev/null
ctl sd2 attach
ck "put in later: told" 'grep -q inserted "$T/toasts"'
ck "left in use: checked, and said" '[ -e "$T/fsck" ] && grep -qx SD2_REPAIRED=1 "$T/run/storage/sd2.status"'
[ $fail = 0 ] && echo "[PASS] storagectl-start" || cat "$T/err"
exit $fail
