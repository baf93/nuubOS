#!/bin/sh
set -eu

BINARIES="${1:?missing images directory}"
SCRIPT_DIR="$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)"

cp "$SCRIPT_DIR/nuubos.cfg" "$BINARIES/nuubos.cfg"

# A platform the maker's system starts from the card's first partition: its
# start files and the kernel of slot A (platform-boot, card).
CARD="${TARGET_DIR:-}/usr/share/nuubos/card"
if [ -n "${TARGET_DIR:-}" ] && [ -d "$CARD" ]; then
    rm -rf "$BINARIES/boot" "$BINARIES/nuubos"
    cp -r "$CARD/boot" "$CARD/nuubos" "$BINARIES/"
    mkdir "$BINARIES/nuubos/a"
    cp "$TARGET_DIR/boot/zImage" "$TARGET_DIR"/boot/*.dtb "$BINARIES/nuubos/a/"
fi
