#!/bin/sh
# Host test: the start of a new card (main.rs). An empty Home came before the
# initial setup, and there the D-pad went back from the choice of the Confirm
# button to the language, for ever (2026-12-27).
# Run: sh package/nuubos/nuubui-home/tests/start.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
RUSTC="$(command -v rustc || ls "$HERE"/../../../../output/*/host/bin/rustc 2>/dev/null | head -1)"
[ -n "$RUSTC" ] || { echo "[FAIL] no rustc: neither installed nor in output/*/host"; exit 1; }
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
M="$HERE/../src/src/main.rs"
{
    echo 'use std::time::Duration;'
    sed -n '/^fn home_deadline(/,/^}$/p' "$M"
    grep -E '^fn (oob_to_language|oob_swaps)\(' "$M"
    echo "#[cfg(test)]"; sed -n "/^mod start_tests {\$/,/^}\$/p" "$M"
} > "$T/t.rs"
"$RUSTC" --edition 2021 --test -o "$T/t" "$T/t.rs" 2>&1 && "$T/t" | tee "$T/out" && grep -q ' 3 passed' "$T/out"
