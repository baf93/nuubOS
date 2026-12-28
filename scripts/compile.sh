#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

BR="$ROOT/external/buildroot"
PLATFORM="${NUUBOS_PLATFORM:-h700}"
OUT="$ROOT/output/$PLATFORM"
DEFCONFIG="$("$ROOT/scripts/defconfig.sh" "$PLATFORM")"

JOBS="${BR2_JLEVEL:-8}"

CLEAN=0

if [[ "${1:-}" == "--clean" ]]; then
    CLEAN=1
    shift
fi

"$ROOT/scripts/prepare-buildroot.sh" apply

cleanup()
{
    "$ROOT/scripts/prepare-buildroot.sh" restore || true
}

trap cleanup EXIT

if (( CLEAN )); then
    echo "===== CLEAN OUTPUT ====="
    rm -rf "$OUT"
fi

echo "===== DEFCONFIG ====="

make -C "$BR" \
    O="$OUT" \
    BR2_EXTERNAL="$ROOT" \
    BR2_DEFCONFIG="$DEFCONFIG" \
    defconfig

echo
echo "===== BUILD ====="

make -C "$BR" \
    O="$OUT" \
    BR2_EXTERNAL="$ROOT" \
    BR2_JLEVEL="$JOBS" \
    "$@"
