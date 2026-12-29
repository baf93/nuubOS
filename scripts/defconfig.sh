#!/usr/bin/env bash
# defconfig.sh [platform]: writes output/<platform>.defconfig = what nuubOS is
# (board/nuubos/common/nuubos.config) + that platform's hardware
# (board/nuubos/platform/<platform>/platform.config) - what it cannot do
# (its without.config, if any), and prints its path.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PLATFORM="${1:-${NUUBOS_PLATFORM:-h700}}"
HARDWARE="$ROOT/board/nuubos/platform/$PLATFORM/platform.config"
OUT="$ROOT/output/$PLATFORM.defconfig"

[[ -f "$HARDWARE" ]] || { echo "unknown platform: $PLATFORM" >&2; exit 1; }
mkdir -p "$ROOT/output"
cat "$HARDWARE" "$ROOT/board/nuubos/common/nuubos.config" > "$OUT.tmp"
WITHOUT="${HARDWARE%platform.config}without.config"
[[ -f "$WITHOUT" ]] && cat "$WITHOUT" >> "$OUT.tmp"
mv "$OUT.tmp" "$OUT"
echo "$OUT"
