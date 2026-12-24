#!/bin/sh
# The small compositor on the host: a fake display, a real Wayland client,
# address and undefined behaviour checks. Needs gcc, wayland, xkbcommon, libdrm.
set -eu
export ASAN_OPTIONS=detect_leaks=0 # the client never frees; what gamewl.c leaves is counted
D="$(cd "$(dirname "$0")" && pwd)"; SRC="$D/../src"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
mkdir "$T/run"; ln -s /dev/null "$T/gpu"
for x in "$SRC"/protocols/*.xml; do
	n="$(basename "$x" .xml)"
	wayland-scanner server-header "$x" "$T/$n.h"; wayland-scanner client-header "$x" "$T/$n-client.h"; wayland-scanner private-code "$x" "$T/$n.c"
done
gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -DRUNTIME="\"$T/run\"" -DGPU="\"$T/gpu\"" -DCARD='"/dev/null"' \
	-I"$T" -I"$SRC/csrc" -I"$D/screen" $(pkg-config --cflags libdrm) -o "$T/test" "$D"/screen/*.c \
	"$SRC"/csrc/game*.c "$T"/*.c $(pkg-config --libs wayland-server wayland-client xkbcommon) -lpthread
"$T/test" "$@"
if [ $# = 0 ] && command -v Xwayland >/dev/null; then
	rm "$T/gpu" # none at all, as on a Mini Flip
	"$T/test" wait > "$T/x" 2>"$T/xlog" & p=$!
	sleep 1
	XDG_RUNTIME_DIR="$T/run" WAYLAND_DISPLAY="$T/run/wayland-0" timeout 4 Xwayland :87 -shm -geometry 320x240 -retro -nolisten tcp >"$T/xw" 2>&1 || true
	wait $p
	if grep -qE 'pictures [1-9][0-9]*' "$T/x"; then echo "ok   Xwayland without GPU: $(cat "$T/x")"; else echo "FAIL Xwayland: $(cat "$T/x"; tail -5 "$T/xw" "$T/xlog")"; exit 1; fi
fi
