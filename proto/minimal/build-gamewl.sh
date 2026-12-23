#!/usr/bin/env bash
# Builds gamewl with the main tree's toolchain, in the development container
# (main tree read-only). usage: build-gamewl.sh MAIN_TREE
set -eu
MAIN="$(cd "$1" && pwd)"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="$ROOT/output/minimal"
mkdir -p "$OUT/gamewl"
docker run --rm --user "$(id -u):$(id -g)" -v "$MAIN:/workspace:ro" -v "$ROOT/proto/minimal:/src:ro" -v "$OUT/gamewl:/out" -w /out nuubos-dev:0.5 sh -c '
H=/workspace/output/h700/host; S=$H/aarch64-buildroot-linux-gnu/sysroot; P=$S/usr/share/wayland-protocols/stable
for x in xdg-shell/xdg-shell linux-dmabuf/linux-dmabuf-v1; do n=${x##*/}
	$H/bin/wayland-scanner server-header $P/$x.xml $n.h && $H/bin/wayland-scanner private-code $P/$x.xml $n.c || exit 1
done
$H/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -I. -I$S/usr/include/libdrm -o gamewl /src/gamewl.c xdg-shell.c linux-dmabuf-v1.c -lwayland-server -ldrm'
ls -la "$OUT/gamewl/gamewl"
