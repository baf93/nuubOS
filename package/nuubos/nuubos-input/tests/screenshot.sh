#!/bin/sh
# nuubos-screenshot on the host, on made-up planes: a video under the menu, a
# scaled and a cut picture, a panel on its side.
set -eu
D="$(cd "$(dirname "$0")" && pwd)"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir -p "$T/inc/nuubos"; printf 'struct nuubos_notify { int x; };\n#define nuubos_notify_begin(...) ((void)0)\n#define nuubos_notify_send(...) 0\n' > "$T/inc/nuubos/notify.h"
gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-unused-variable -Wno-unused-but-set-variable -fsanitize=address,undefined -D_GNU_SOURCE -Dmain=screenshot_main -Wno-unused-parameter -I"$T/inc" $(pkg-config --cflags libdrm) -o "$T/test" \
	-include "$D/../src/screenshot.c" "$D/screenshot/planes.c" -lz
"$T/test"
