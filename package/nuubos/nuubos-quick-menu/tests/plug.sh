#!/bin/sh
# screen.c on the host: the H700's two display pipes made up (kms.c), a TV
# plugged in and out, the hand-over at power off.
set -eu
D="$(cd "$(dirname "$0")" && pwd)"; SRC="$D/../src"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
gcc -std=gnu17 -g -O1 -Wall -Wextra -Wno-missing-field-initializers -fsanitize=address,undefined -DCONF="\"$T/conf\"" \
	-include "$D/plug/kms.h" -I"$SRC/csrc" $(pkg-config --cflags libdrm) -o "$T/test" "$D/plug/kms.c" "$SRC/csrc/screen.c" -lpthread
for t in panel tv crt side; do
	rm -f "$T/conf"; [ $t = crt ] && echo HDMI_TV_SIGNAL=576i > "$T/conf"
	"$T/test" $t 2>"$T/log" || { cat "$T/log"; exit 1; }
done
