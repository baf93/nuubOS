#!/usr/bin/env bash
# Type check of Home and the Quick Menu on the PC, without the container: the
# main tree's finished toolchain is only run, the crates are a copy. No program
# comes out of it.
# OWN_C=1: csrc/ through build.rs, as the real build does.
# usage: check-rust.sh MAIN_TREE [nuubui-home|nuubos-quick-menu]
set -eu
MAIN="$(cd "$1" && pwd)"; PKG="${2:-nuubui-home}"; H="$MAIN/output/h700/host/bin"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="$ROOT/output/minimal"
[ -d "$OUT/cargo-home" ] || cp -a --reflink=auto "$MAIN/dl/br-cargo-home" "$OUT/cargo-home"
for p in nuubui-home nuubos-quick-menu; do rsync -a --delete --exclude vendor "$ROOT/package/nuubos/$p/src/" "$OUT/$p/"; done
[ -d "$OUT/$PKG/vendor/i-slint-core" ] || { echo "run build-home.sh once first (patched i-slint-core)"; exit 1; }
"$ROOT/proto/minimal/build-screen.sh" "$MAIN" >/dev/null
cd "$OUT/$PKG"
export CARGO_HOME="$OUT/cargo-home" CARGO_TARGET_DIR="$OUT/target-check" NUUBOS_SCREEN_LIB="$OUT/lib" PATH="$H:/usr/bin:/bin" \
	CC_aarch64_unknown_linux_gnu="$H/aarch64-buildroot-linux-gnu-gcc" CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER="$H/aarch64-buildroot-linux-gnu-gcc" \
	PKG_CONFIG="$H/pkg-config" PKG_CONFIG_ALLOW_CROSS=1
[ -z "${OWN_C:-}" ] || unset NUUBOS_SCREEN_LIB
exec nice -n 19 cargo check --offline -j 4 --target aarch64-unknown-linux-gnu
