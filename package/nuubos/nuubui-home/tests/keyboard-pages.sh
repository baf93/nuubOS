#!/bin/sh
# Host test: a page that owns Home's input (its own ACTIVE) and opens the
# system keyboard gives the buttons to it. The Netplay page did not: the code
# of a direct network could not be typed (user, 2026-12-31).
# Run: sh package/nuubos/nuubui-home/tests/keyboard-pages.sh
S="$(cd "$(dirname "$0")/../src/src" && pwd)"
FAIL=0; N=0
for f in $(grep -l 'open_system_keyboard(' "$S"/*.rs); do
    grep -q '^pub\(([a-z]*)\)\{0,1\} static ACTIVE: AtomicBool' "$f" || continue
    N=$((N + 1))
    sed -n '/^pub\(([a-z]*)\)\{0,1\} fn handle_[a-z_]*(/,/^}/p' "$f" | grep -q 'get_settings_view() == 6' ||
        { echo "[FAIL] ${f##*/}: the page does not give the buttons to the keyboard"; FAIL=1; }
done
[ "$N" -ge 3 ] || { echo "[FAIL] only $N pages found: has the code changed?"; FAIL=1; }
[ "$FAIL" = 0 ] && echo "[PASS] keyboard-pages ($N pages)"
exit "$FAIL"
