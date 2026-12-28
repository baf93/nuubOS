#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

BR="$ROOT/external/buildroot"
PLATFORM="${NUUBOS_PLATFORM:-h700}"
OUT="$ROOT/output/$PLATFORM"
DEFCONFIG="$("$ROOT/scripts/defconfig.sh" "$PLATFORM")"

"$ROOT/scripts/prepare-buildroot.sh" apply

cleanup()
{
    "$ROOT/scripts/prepare-buildroot.sh" restore || true
}

trap cleanup EXIT

make -C "$BR" \
    O="$OUT" \
    BR2_EXTERNAL="$ROOT" \
    BR2_DEFCONFIG="$DEFCONFIG" \
    defconfig
