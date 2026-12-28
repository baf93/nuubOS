#!/bin/sh
# Host check: the C splash renderer (kernel fbdev + labwc first frame) and
# the Rust port (nuubUI, Quick Menu) give identical pixels, and the words of
# Restart and Power Off exist in every language and fit every screen.
#   sh tools/splash-check/run.sh
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
T="$ROOT/.cache/nuubos/splash-check"
mkdir -p "$T" || exit 1
RUSTC="${RUSTC:-$(command -v rustc || echo "$ROOT/output/h700/host/bin/rustc")}"
FAIL=0
cc -O2 -Wall -Wextra -Werror -D_GNU_SOURCE -I"$ROOT/package/nuubos/nuubos-notify/src" $(pkg-config --cflags libdrm) -o "$T/c" "$ROOT/package/nuubos/nuubos-splash/src/nuubos-splash.c" $(pkg-config --libs libdrm) || exit 1
"$RUSTC" -O --edition 2021 -o "$T/r" "$ROOT/tools/splash-check/main.rs" || exit 1
cmp -s "$ROOT/package/nuubos/nuubui-home/src/src/splash_core.rs" "$ROOT/package/nuubos/nuubos-quick-menu/src/src/splash_core.rs" ||
    { echo "[FAIL] nuubui-home and nuubos-quick-menu splash_core.rs differ"; FAIL=1; }
cmp -s "$ROOT/package/nuubos/nuubui-home/src/src/splash.rs" "$ROOT/package/nuubos/nuubos-quick-menu/src/src/splash.rs" ||
    { echo "[FAIL] nuubui-home and nuubos-quick-menu splash.rs differ"; FAIL=1; }
python3 "$ROOT/tools/splash-check/words.py" --check || { echo "[FAIL] words"; FAIL=1; }
for size in 640x480 720x720 720x480 480x640 1024x768 1280x720 1920x1080 1024x600 480x320; do
    "$T/r" - "${size%x*}" "${size#*x}" words || { echo "[FAIL] words at $size"; FAIL=1; }
done
printf 'background=#0e0f0c\ntext=#f3f6ef\naccent=#95cf4a\nsurface=#272a23\n' > "$T/pal"
for size in 640x480 720x720 1280x720 1920x1080 1024x600 480x320; do
    w=${size%x*}; h=${size#*x}
    for mode in boot reboot poweroff full; do
        for pal in "" "$T/pal"; do
            "$T/c" --ppm "$T/c.ppm" "$w" "$h" "$mode" $pal
            "$T/r" "$T/r.ppm" "$w" "$h" "$mode" $pal
            cmp -s "$T/c.ppm" "$T/r.ppm" || { echo "[FAIL] $size $mode ${pal:+mood}"; FAIL=1; }
        done
    done
    # The last picture (C) keeps the word nuubUI showed.
    for t in "Power Off" "ปิดเครื่อง" "重新啟動" "Käynnistä uudelleen"; do
        "$T/r" "$T/word" 0 0 "file:$t"
        "$T/c" --ppm "$T/c.ppm" "$w" "$h" poweroff "$T/pal" "$T/word"
        "$T/r" "$T/r.ppm" "$w" "$h" "word:$t" "$T/pal"
        cmp -s "$T/c.ppm" "$T/r.ppm" || { echo "[FAIL] $size $t"; FAIL=1; }
    done
done
[ "$FAIL" = 0 ] && echo "[PASS] splash renderers identical"
exit "$FAIL"
