#!/usr/bin/env bash
# The small compositor (nuubos-quick-menu/src/csrc) as a shared library, in
# seconds: development only. usage: build-screen.sh MAIN_TREE
set -eu
MAIN="$(cd "$1" && pwd)"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
mkdir -p "$ROOT/output/minimal/lib"
docker run --rm --user "$(id -u):$(id -g)" -v "$MAIN:/workspace:ro" -v "$ROOT/package/nuubos/nuubos-quick-menu/src:/src:ro" -v "$ROOT/output/minimal/lib:/out" -w /out nuubos-dev:0.5 sh -ec '
H=/workspace/output/h700/host; S=$H/aarch64-buildroot-linux-gnu/sysroot
for n in xdg-shell linux-dmabuf-v1; do
	$H/bin/wayland-scanner server-header /src/protocols/$n.xml $n.h; $H/bin/wayland-scanner private-code /src/protocols/$n.xml $n.c
done
$H/bin/aarch64-buildroot-linux-gnu-gcc -O2 -Wall -Wextra -Wno-missing-field-initializers -shared -fPIC -I. -I/src/csrc -I$S/usr/include/libdrm \
	-o libnuubos_screen.so /src/csrc/screen.c /src/csrc/gamewl.c xdg-shell.c linux-dmabuf-v1.c -lwayland-server -ldrm'
ls -la "$ROOT/output/minimal/lib/libnuubos_screen.so"
