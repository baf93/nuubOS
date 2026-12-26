#!/bin/sh
# Host test for package/emulators/flycast-standalone/flycast-standalone.sh:
# a new user gets the seeded emu.cfg in their language, an existing one keeps
# theirs, and nuubOS's settings arrive as -config values of the session only.
# Run: sh package/nuubos/nuubos-emulation/tests/flycast-standalone-defaults.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../../../emulators/flycast-standalone"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

sed -e 's|exec /usr/lib/flycast/flycast|exec echo|' \
    -e "s|/usr/share/nuubos/emulation/standalone/flycast-emu.cfg|$SRC/emu.cfg|" \
    "$SRC/flycast-standalone.sh" > "$T/w.sh"
run() { d="$1"; shift; env NUUBOS_CONFIG="$d" NUUBOS_SAVES="$T/saves" NUUBOS_BIOS="$T/bios" "$@" sh "$T/w.sh" "/roms/A Game.chd"; }

out="$(run "$T/new" NUUBOS_LANGUAGE=it)"
ck "no choice, no -config" '[ "$out" = "/roms/A Game.chd" ]'
ck "memory card folder" '[ -d "$T/bios/dc" ]'
ck "seeded in the user's language" '[ "$(sed -n 1,3p "$T/new/emu.cfg" | tr "\n" " ")" = "[config] Dreamcast.Language = 5 UILanguage = it " ]'
ck "seed whole" '[ "$(grep -vc "Language = " "$T/new/emu.cfg")" = "$(wc -l < "$SRC/emu.cfg")" ]'
run "$T/br" NUUBOS_LANGUAGE=pt-br > /dev/null
ck "a language the console does not have" 'grep -qx "Dreamcast.Language = 1" "$T/br/emu.cfg" && grep -qx "UILanguage = pt_BR" "$T/br/emu.cfg"'
echo mine > "$T/new/emu.cfg"
run "$T/new" NUUBOS_LANGUAGE=de > /dev/null
ck "the user's settings kept" '[ "$(cat "$T/new/emu.cfg")" = mine ]'

out="$(run "$T/new" NUUBOS_RESOLUTION=2x NUUBOS_FRAMESKIP=auto NUUBOS_ACCURACY=accurate)"
ck "resolution, frameskip, accuracy" '[ "$out" = "-config config:rend.Resolution=960,config:pvr.AutoSkipFrame=1,config:rend.PerStripSorting=no /roms/A Game.chd" ]'
out="$(run "$T/new" NUUBOS_RESOLUTION=1x NUUBOS_FRAMESKIP=max NUUBOS_ACCURACY=fast)"
ck "the other way" '[ "$out" = "-config config:rend.Resolution=480,config:pvr.AutoSkipFrame=2,config:rend.PerStripSorting=yes /roms/A Game.chd" ]'
out="$(run "$T/new" NUUBOS_PICTURE_INTEGER=1 NUUBOS_PICTURE_FILTER=pixel)"
ck "whole pixels and nearest" '[ "$out" = "-config config:rend.IntegerScale=yes,config:rend.LinearInterpolation=no /roms/A Game.chd" ]'

[ "$FAIL" = 0 ] && echo "[PASS] flycast standalone defaults"
exit "$FAIL"
