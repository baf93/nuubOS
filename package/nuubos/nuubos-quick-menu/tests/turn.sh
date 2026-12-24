#!/bin/sh
# gameturn.c on this computer's own GPU: a picture turned for a panel on its
# side. Skipped without one.
set -eu
D="$(cd "$(dirname "$0")" && pwd)"; SRC="$D/../src"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT
[ -w /dev/dri/renderD128 ] || { echo "skip no GPU here"; exit 0; }
gcc -std=gnu17 -g -O1 -Wall -Wextra -I"$SRC/csrc" $(pkg-config --cflags libdrm) -o "$T/test" "$D/turn/turn.c" "$SRC/csrc/gameturn.c" -lgbm
"$T/test"
