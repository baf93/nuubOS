#!/usr/bin/env bash
# csrc/ for the PC as a shared library, on the made-up H700 of tests/plug/kms.c.
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; Q="$ROOT/package/nuubos/nuubos-quick-menu"; OUT="$ROOT/output/minimal/pc"; mkdir -p "$OUT/gen" "$OUT/obj"
for x in "$Q"/src/protocols/*.xml; do n="$(basename "$x" .xml)"; wayland-scanner server-header "$x" "$OUT/gen/$n.h"; wayland-scanner private-code "$x" "$OUT/gen/$n.c"; done
for c in "$Q"/src/csrc/*.c "$Q/tests/plug/kms.c" "$OUT"/gen/*.c; do
	case "$c" in */screen.c) own=(-include "$Q/tests/plug/kms.h") ;; *) own=() ;; esac
	gcc -std=gnu17 -g -O2 -Wall -Wextra -Wno-missing-field-initializers -fPIC -DPC "${own[@]}" -I"$OUT/gen" -I"$Q/src/csrc" \
		$(pkg-config --cflags libdrm) -c -o "$OUT/obj/$(basename "$c" .c).o" "$c"
done
gcc -shared -o "$OUT/libnuubos_screen.so" "$OUT"/obj/*.o -lwayland-server -lxkbcommon -ldl -lpthread -Wl,-Bsymbolic -ldrm
