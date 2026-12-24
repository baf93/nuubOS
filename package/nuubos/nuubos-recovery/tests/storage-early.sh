#!/bin/sh
# Host test for storage-early.sh: USERDATA mounted beside S03nuubos-state, its
# scripts run once and rcS's own calls get the result.
# Run: sh package/nuubos/nuubos-recovery/tests/storage-early.sh
O="$(cd "$(dirname "$0")/../../../../board/nuubos/common/rootfs-overlay" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }
mkdir -p "$T/init.d"
sed "s#=/run/nuubos/#=$T/#" "$O/usr/lib/nuubos/storage-early.sh" > "$T/lib.sh"
export NUUBOS_INITD="$T/init.d"
for f in S04nuubos-userdata S05nuubos-storage; do
	cat > "$T/init.d/$f" <<P
#!/bin/sh
. "$T/lib.sh"
nuubos_storage_early_result $f; RC=\$?
[ "\$RC" -eq 100 ] || exit "\$RC"
sleep 0.2; echo $f >> "$T/log"; [ $f = S05nuubos-storage ] && exit 3; exit 0
P
	chmod +x "$T/init.d/$f"
	# The product's scripts begin their start the same way.
	ck "$f asks" 'grep -q "nuubos_storage_early_result $f" "$O/etc/init.d/$f"'
done
"$T/init.d/S04nuubos-userdata"
ck "not early: it works by itself" '[ "$(cat "$T/log")" = S04nuubos-userdata ]'
rm -f "$T/log"; . "$T/lib.sh"
mkdir -p "$NUUBOS_EARLY"; : > "$NUUBOS_EARLY/S04nuubos-userdata"; : > "$NUUBOS_EARLY/S05nuubos-storage"
nuubos_storage_early &
"$T/init.d/S04nuubos-userdata"; A=$?
"$T/init.d/S05nuubos-storage"; B=$?
ck "waited for, once each, in order" '[ "$(tr "\n" " " < "$T/log")" = "S04nuubos-userdata S05nuubos-storage " ]'
ck "with their results" '[ "$A" = 0 ] && [ "$B" = 3 ]'
"$T/init.d/S05nuubos-storage"
ck "a later start works again" '[ "$(wc -l < "$T/log")" = 3 ]'
[ "$FAIL" = 0 ] && echo "[PASS] storage-early"
exit "$FAIL"
