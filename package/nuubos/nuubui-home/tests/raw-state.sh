#!/bin/sh
# Host test: a state's name from a daemon ("charging") is compared, never shown:
# System Information said "79% • charging" in every language (2026-12-28).
# Run: sh package/nuubos/nuubui-home/tests/raw-state.sh
H="$(cd "$(dirname "$0")" && pwd)/../src"
if grep -nE '(\+ |(text|value|detail): )root\.[a-z-]*-state *([;:,}+]|$)' "$H/ui/home.slint" "$H/quick-menu/ui/quick_menu.slint" "$H/../../nuubos-quick-menu/src/ui/quick_menu.slint" 2>/dev/null; then
    echo "[FAIL] a state shown as it comes from the daemon"; exit 1
fi
echo "[PASS] no raw state on the screen"
