#!/bin/sh
# Host test: the console backup (nuubos-sd2-backup run) on folders: what is
# deleted is kept with the versions, and with SD1's data not mounted the backup
# stays as it is. Run: sh package/nuubos/nuubos-files/tests/console-backup.sh
here="$(cd "$(dirname "$0")" && pwd)"; T="$(mktemp -d)"; trap 'rm -rf "${T:?}"' EXIT
command -v rsync >/dev/null || { echo "[FAIL] rsync needed"; exit 1; }
fail=0; ck() { eval "$2" || { echo "[FAIL] $1"; fail=1; }; }
S="$here/../../../../board/nuubos/common/rootfs-overlay/usr/sbin/nuubos-sd2-backup"
sed -e "s#/userdata#$T/userdata#g; s#/state/#$T/state/#g; s#/run/nuubos#$T/run#g; s#/media#$T/media#g" \
    -e "s#^MOUNTS=.*#MOUNTS=$T/mounts#" -e 's#^sid()#sid() { echo abc; }\nold_sid()#' "$S" > "$T/backup"
U="$T/userdata"; mkdir -p "$U/users/a/saves/gb" "$U/users/a/states" "$U/bios" "$T/state/users/a" "$T/state/config" "$T/state/storage" "$T/run/storage" "$T/media/sd2"
echo save > "$U/users/a/saves/gb/x.srm"; echo bios > "$U/bios/b.bin"; echo USER_NAME=A > "$T/state/users/a/profile.conf"
echo SETUP_COMPLETE=1 > "$T/state/config/nuubos.conf"
printf 'SD2_STATE=ready\nSD2_SLOT=1\n' > "$T/run/storage/sd2.status"
echo "/dev/x $U exfat rw 0 0" > "$T/mounts"
run() { sh "$T/backup" run "$1" > "$T/out" 2>&1; }
D="$T/media/sd2/nuubos-backup/abc"
run auto; ck "a backup is made" '[ -f "$D/MANIFEST" ] && [ "$(cat "$D/data/saves/a/saves/gb/x.srm")" = save ] && [ -f "$D/data/bios/b.bin" ] || { cat "$T/out"; false; }'
# SD1's data did not mount: the folder is there, empty, or it is not.
mv "$U" "$T/aside"; : > "$T/mounts"
for how in empty none; do
    [ $how = none ] && rm -rf "$U" || mkdir -p "$U/users" "$U/bios"
    run auto; code=$?
    ck "data not mounted ($how): refused, the backup whole" '[ $code != 0 ] && [ -f "$D/data/saves/a/saves/gb/x.srm" ] && [ -f "$D/data/bios/b.bin" ]'
done
rm -rf "$U"; mv "$T/aside" "$U"; echo "/dev/x $U exfat rw 0 0" > "$T/mounts"
rm -rf "$U/bios" "$U/users/a/saves/gb/x.srm"; sleep 1
run auto
ck "deleted: gone from the copy, kept in the versions" '[ ! -e "$D/data/bios" ] && [ ! -e "$D/data/saves/a/saves/gb/x.srm" ] && [ -f "$(ls "$D"/versions/*/bios/b.bin)" ] && [ -f "$(ls "$D"/versions/*/saves/a/saves/gb/x.srm)" ]'
[ $fail = 0 ] && echo "[PASS] console-backup"; exit $fail
