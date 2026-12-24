#!/usr/bin/env bash
# A Slint crate being worked on -> its last patch in patches/packages, on top of
# the ones before: slint-patch.sh sw|core
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
case "$1" in
	sw) C=i-slint-renderer-software N=0001-draw-large-regions-with-several-threads.patch ;;
	core) C=i-slint-core N=0003-less-work-per-frame.patch ;;
esac
D="$ROOT/patches/packages/$C"; cd "$ROOT/output/minimal"; T="$(mktemp -d)"; trap 'rm -rf "$T"' EXIT; mkdir "$T/a"
tar -xzf cargo-home/registry/cache/*/$C-1.18.1.crate -C "$T/a" --strip-components=1
for p in "$D"/*.patch; do [ "$(basename "$p")" = "$N" ] || patch -s -d "$T/a" -p1 <"$p"; done
cp -r "$1" "$T/b"; 
{ sed '/^---$/q' "$D/$N"; (cd "$T"; diff -ruN -x '*.orig' a b || true) | grep -v '^Only in' | sed -E 's/^((---|\+\+\+) [^\t]*)\t.*/\1/'; } > "$T/p"; cp "$T/p" "$D/$N"
