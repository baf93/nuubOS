#!/usr/bin/env bash
# The patched Slint crates, as nuubui-home.mk unpacks them: vendor.sh CRATES FOLDER
set -eu
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; CRATES="$1"; TO="$2"
for c in i-slint-core i-slint-renderer-software; do
	sum="$(cat "$ROOT"/patches/packages/$c/*.patch | sha1sum)"
	[ "$(cat "$TO/$c/.patched" 2>/dev/null)" != "$sum" ] || continue
	rm -rf "${TO:?}/$c"; mkdir -p "$TO/$c"
	tar -xzf "$CRATES"/registry/cache/*/$c-1.18.1.crate -C "$TO/$c" --strip-components=1
	for p in "$ROOT"/patches/packages/$c/*.patch; do patch -s -d "$TO/$c" -p1 <"$p"; done
	echo "$sum" > "$TO/$c/.patched"
done
