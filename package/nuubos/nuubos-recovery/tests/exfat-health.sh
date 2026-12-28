#!/bin/sh
# Host test for exfat-health.sh: what a power cut leaves of USERDATA is
# repaired, with the files still there. Images in a temporary folder, no mount.
# Run: sh package/nuubos/nuubos-recovery/tests/exfat-health.sh
O="$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay" && pwd)"
for t in mkfs.exfat fsck.exfat; do command -v $t >/dev/null || { echo "[SKIP] no $t"; exit 0; }; done
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
. "$O/usr/lib/nuubos/exfat-health.sh"
truncate -s 64M "$T/base" && mkfs.exfat -L NUUBOS_DATA "$T/base" >/dev/null || exit 1
zero() { dd if=/dev/zero of="$T/img" bs=1 seek="$1" count="$2" conv=notrunc 2>/dev/null; }
# try NAME RESULT [OFFSET LENGTH]: dirty volume, those bytes zeroed
try() {
	cp "$T/base" "$T/img"; printf '\002' | dd of="$T/img" bs=1 seek=106 conv=notrunc 2>/dev/null
	[ -z "$3" ] || zero "$3" "$4"
	nuubos_exfat_prepare "$T/img" "$T/health" >/dev/null 2>&1; rc=$?
	r="$(nuubos_exfat_health_value "$T/health" RESULT)"; d="$(nuubos_exfat_health_value "$T/health" DIRTY_AFTER)"
	case "$2" in REPAIRED) [ "$rc/$r/$d" = 0/REPAIRED/0 ];; *) [ "$rc/$r" = 1/ERROR ];; esac ||
		{ echo "[FAIL] $1: rc=$rc $r dirty=$d"; FAIL=1; }
}
u32() { od -An -tu4 -j "$1" -N 4 "$T/base" | tr -d ' '; }
FAT=$(( $(u32 80) * 512 )); SPC=$((1 << $(od -An -tu1 -j 109 -N 1 "$T/base")))
ROOT=$(( ($(u32 88) + ($(u32 96) - 2) * SPC) * 512 ))
try "not unmounted" REPAIRED
try "boot region checksum" REPAIRED 5632 512
try "allocation table" REPAIRED "$FAT" 512
try "root folder gone: said, not hidden" ERROR "$ROOT" 512
# New cards: 32 KB blocks. A small file takes a whole one, 128 KB of a 64 GB
# card with exfatprogs' own choice (audit 2026-12-28: 4 GB lost).
for f in etc/init.d/S04nuubos-userdata usr/sbin/nuubos-storagectl; do
	c="$(sed -n 's/.*mkfs\.exfat \(.*\)-L.*/\1/p' "$O/$f")"
	truncate -s 300M "$T/new"; mkfs.exfat $c -L X "$T/new" >/dev/null
	[ "$(od -An -tu1 -j 109 -N 1 "$T/new" | tr -d ' ')" = 6 ] || { echo "[FAIL] $f: not 32 KB blocks"; FAIL=1; }
done
[ "$FAIL" = 0 ] && echo "[PASS] exfat-health"
exit "$FAIL"
