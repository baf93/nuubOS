#!/usr/bin/env bash
# nuubUI for this PC, to run it on a made-up display (pc-run.sh): the main
# tree's rustc only, the PC's own C libraries. usage: pc-build.sh MAIN_TREE
set -eu
MAIN="$(cd "$1" && pwd)"; H="$MAIN/output/h700/host/bin"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="$ROOT/output/minimal"
for p in nuubui-home nuubos-quick-menu; do rsync -a --delete --exclude vendor "$ROOT/package/nuubos/$p/src/" "$OUT/$p/"; done
"$ROOT/proto/minimal/pc-screen.sh"
"$ROOT/proto/minimal/vendor.sh" "$OUT/cargo-home" "$OUT/nuubui-home/vendor"
cd "$OUT/nuubui-home"
mkdir -p "$OUT/pc/bin"; for t in cargo rustc rustdoc; do ln -sf "$H/$t" "$OUT/pc/bin/$t"; done
export PATH="$OUT/pc/bin:/usr/bin:/bin" CARGO_HOME="$OUT/cargo-home" CARGO_TARGET_DIR="$OUT/target-pc" NUUBOS_SCREEN_LIB="$OUT/pc" \
	CARGO_PROFILE_RELEASE_LTO=off CARGO_PROFILE_RELEASE_CODEGEN_UNITS=16 CARGO_PROFILE_RELEASE_STRIP=false CARGO_PROFILE_RELEASE_DEBUG=1 \
	RUSTFLAGS="-C linker=/usr/bin/gcc -L native=/usr/lib"
exec nice -n 19 cargo build --release --offline -j "${JOBS:-4}" --target x86_64-unknown-linux-gnu
