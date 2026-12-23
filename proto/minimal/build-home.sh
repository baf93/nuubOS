#!/usr/bin/env bash
# Prototype build of nuubUI from this worktree, in the development container
# (like tools/ui-shot): the main tree is read-only and lends its toolchain and
# crate cache, everything written stays in this worktree's output/.
# usage: build-home.sh MAIN_TREE [release|fast] [nuubui-home|nuubos-quick-menu]
set -eu
MAIN="$(cd "$1" && pwd)"; MODE="${2:-fast}" PKG="${3:-nuubui-home}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; OUT="$ROOT/output/minimal"
[ -z "$(docker ps -q)" ] || { echo "another build is running"; exit 1; }
mkdir -p "$OUT/$PKG" "$OUT/target"
for p in nuubui-home nuubos-quick-menu; do rsync -a --delete --exclude vendor "$ROOT/package/nuubos/$p/src/" "$OUT/$p/"; done
if [ ! -d "$OUT/$PKG/vendor/i-slint-core" ]; then
    mkdir -p "$OUT/$PKG/vendor/i-slint-core"
    tar -xzf "$MAIN"/dl/br-cargo-home/registry/cache/*/i-slint-core-1.18.1.crate -C "$OUT/$PKG/vendor/i-slint-core" --strip-components=1
    for p in "$ROOT"/patches/packages/i-slint-core/*.patch; do patch -s -d "$OUT/$PKG/vendor/i-slint-core" -p1 <"$p"; done
fi
LTO=true CGU=1; [ "$MODE" = release ] || { LTO=off CGU=16; }
[ "$MODE" = release ] || { "$ROOT/proto/minimal/build-screen.sh" "$MAIN"; DEV="-e NUUBOS_SCREEN_LIB=/proto/lib"; }
docker run --rm --user "$(id -u):$(id -g)" -e HOME=/tmp ${DEV:-} \
    -e CARGO_HOME=/workspace/dl/br-cargo-home -e CARGO_TARGET_DIR=/proto/target \
    -e CARGO_PROFILE_RELEASE_LTO=$LTO -e CARGO_PROFILE_RELEASE_CODEGEN_UNITS=$CGU \
    -e CARGO_TARGET_AARCH64_UNKNOWN_LINUX_GNU_LINKER=/workspace/output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc \
    -e CC_aarch64_unknown_linux_gnu=/workspace/output/h700/host/bin/aarch64-buildroot-linux-gnu-gcc \
    -e PKG_CONFIG=/workspace/output/h700/host/bin/pkg-config -e PKG_CONFIG_ALLOW_CROSS=1 \
    -e PATH=/workspace/output/h700/host/bin:/usr/bin:/bin \
    -v "$MAIN:/workspace:ro" -v "$OUT:/proto" -w /proto/$PKG \
    nuubos-dev:0.5 cargo build --release --offline --target aarch64-unknown-linux-gnu
ls -la "$OUT/target/aarch64-unknown-linux-gnu/release/$PKG"
