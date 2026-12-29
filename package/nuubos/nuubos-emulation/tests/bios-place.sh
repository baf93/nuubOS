#!/bin/sh
# nuubos-biosctl place: a BIOS file left in the bios folder or in a folder
# above its own is copied where the core looks (GitHub #26; Discord,
# 2026-12-29: the C64 ROMs in bios/vice/ instead of bios/vice/C64/).
here="$(cd "$(dirname "$0")" && pwd)"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
fail=0
ok() { if [ "$1" -eq 0 ]; then echo "[PASS] $2"; else echo "[FAIL] $2"; fail=1; fi; }

B="$T/userdata/bios"
mkdir -p "$T/usr/share/nuubos/emulation" "$T/usr/share/libretro/info" "$T/usr/lib/libretro" "$B/vice"
cp "$here/../src/bios.conf" "$T/usr/share/nuubos/emulation/"
printf 'c64|vice_x64\ndreamcast|flycast\n' > "$T/usr/share/nuubos/emulation/cores.conf"
printf 'c64|Commodore 64\ndreamcast|Dreamcast\n' > "$T/usr/share/nuubos/systems.conf"
touch "$T/usr/lib/libretro/vice_x64_libretro.so" "$T/usr/lib/libretro/flycast_libretro.so"
good="$(printf good | md5sum | cut -d' ' -f1)"
cat > "$T/usr/share/libretro/info/vice_x64_libretro.info" <<I
firmware0_desc = "Kernal"
firmware0_path = "vice/C64/kernal-901227-03.bin"
firmware0_opt = "false"
notes = "(!) kernal-901227-03.bin (md5): $good"
I
: > "$T/usr/share/libretro/info/flycast_libretro.info"
run() { NUUBOS_ROOT="$T" sh "$here/../src/nuubos-biosctl" "$@"; }

# The middle folder, the root, its own folder, and a wrong dump nearer
# than a good one.
printf bad > "$B/vice/kernal-901227-03.bin"
printf good > "$B/kernal-901227-03.bin"
printf basic > "$B/vice/basic-901226-01.bin"
printf root > "$B/chargen-901225-01.bin"
printf boot > "$B/dc_boot.bin"
mkdir -p "$B/vice/DRIVES"
printf mine > "$B/vice/DRIVES/dos1541ii-251968-03.bin"
printf other > "$B/vice/dos1541ii-251968-03.bin"
run place c64
[ "$(cat "$B/vice/C64/basic-901226-01.bin" 2>/dev/null)" = basic ]; ok $? "from vice/ to vice/C64/"
[ "$(cat "$B/vice/C64/chargen-901225-01.bin" 2>/dev/null)" = root ]; ok $? "from the bios folder to vice/C64/"
[ "$(cat "$B/vice/C64/kernal-901227-03.bin" 2>/dev/null)" = good ]; ok $? "a file with the wrong checksum is passed over"
[ "$(cat "$B/vice/DRIVES/dos1541ii-251968-03.bin")" = mine ]; ok $? "a file already in place stays"
[ -f "$B/vice/basic-901226-01.bin" ] && [ -f "$B/chargen-901225-01.bin" ]; ok $? "copied, not moved"
[ ! -e "$B/dc/dc_boot.bin" ]; ok $? "only the system asked for"
[ -z "$(find "$B" -name '*.part')" ]; ok $? "no half files"
run status | grep -q '^system=c64.*	ready	4	4$'; ok $? "C64 ready"
[ "$(cat "$B/dc/dc_boot.bin" 2>/dev/null)" = boot ]; ok $? "status places the others"
exit $fail
