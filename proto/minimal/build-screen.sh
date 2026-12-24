#!/usr/bin/env bash
# The small compositor (nuubos-quick-menu/src/csrc) as a shared library, in
# seconds: development only. Runs the finished cross compiler of MAIN_TREE on
# the host: no container, the main tree is only read.
# usage: build-screen.sh MAIN_TREE
set -eu
H="$(cd "$1" && pwd)/output/h700/host"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/package/nuubos/nuubos-quick-menu/src"; OUT="$ROOT/output/minimal/lib"; GEN="$OUT/gen"
mkdir -p "$GEN"
for x in "$SRC"/protocols/*.xml; do
	n="$(basename "$x" .xml)"
	"$H/bin/wayland-scanner" server-header "$x" "$GEN/$n.h"; "$H/bin/wayland-scanner" private-code "$x" "$GEN/$n.c"
done
"$H/bin/aarch64-buildroot-linux-gnu-gcc" -O2 -Wall -Wextra -Wno-missing-field-initializers -shared -fPIC -I"$GEN" -I"$SRC/csrc" \
	-I"$H/aarch64-buildroot-linux-gnu/sysroot/usr/include/libdrm" \
	-o "$OUT/libnuubos_screen.so" "$SRC"/csrc/*.c "$GEN"/*.c -lwayland-server -ldrm -lxkbcommon -Wl,--no-undefined
ls -la "$OUT/libnuubos_screen.so"
