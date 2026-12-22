#!/bin/sh
# Host test for package/emulators/ppsspp-standalone/ppsspp-standalone.sh:
# a new user gets the seeded ppsspp.ini; an existing one gets each nuubOS
# default once, only where the value is still PPSSPP's own (user choices
# stay), and a missing line is added in [Graphics].
# Run: sh package/nuubos/nuubos-emulation/tests/ppsspp-standalone-defaults.sh
HERE="$(cd "$(dirname "$0")" && pwd)"
SRC="$HERE/../../../emulators/ppsspp-standalone"
T="$(mktemp -d)"
trap 'rm -rf "${T:?}"' EXIT
FAIL=0
ck() { if eval "$2"; then :; else echo "[FAIL] $1"; FAIL=1; fi; }

sed -e 's|^exec .*|exit 0|' -e "s|/usr/share/nuubos/emulation/standalone/ppsspp.ini|$SRC/ppsspp.ini|" \
    "$SRC/ppsspp-standalone.sh" > "$T/w.sh"
run() { NUUBOS_CONFIG="$1" NUUBOS_SAVES="$T/saves" sh "$T/w.sh" game.iso; }

# New user: the seed, with every marker.
run "$T/new"
ck "seeded" 'cmp -s "$T/new/ppsspp.ini" "$SRC/ppsspp.ini"'
ck "seed has the low latency defaults" 'grep -qx "LowLatencyPresent = True" "$T/new/ppsspp.ini" && grep -qx "InflightFrames = 2" "$T/new/ppsspp.ini"'
ck "markers" '[ -f "$T/new/.nuubos-defaults-1" ] && [ -f "$T/new/.nuubos-defaults-2" ] && [ -f "$T/new/.nuubos-defaults-3" ]'

# Existing user before defaults 3: still at PPSSPP's values or missing.
mkdir -p "$T/old"
printf '[General]\nX = 1\n[Graphics]\nGraphicsBackend = 0 (OPENGL)\nInflightFrames = 3\n' > "$T/old/ppsspp.ini"
: > "$T/old/.nuubos-defaults-1"
run "$T/old"
ck "backend to Vulkan" 'grep -qx "GraphicsBackend = 3 (VULKAN)" "$T/old/ppsspp.ini"'
ck "missing line added in [Graphics]" '[ "$(sed -n "/^\[Graphics\]/{n;p;}" "$T/old/ppsspp.ini")" = "LowLatencyPresent = True" ]'
ck "default value moved" 'grep -qx "InflightFrames = 2" "$T/old/ppsspp.ini"'

# A user's own choices stay.
mkdir -p "$T/mine"
printf '[Graphics]\nGraphicsBackend = 0 (OPENGL)\nLowLatencyPresent = False\nInflightFrames = 1\n' > "$T/mine/ppsspp.ini"
: > "$T/mine/.nuubos-defaults-1"; : > "$T/mine/.nuubos-defaults-2"
run "$T/mine"
ck "user's backend kept" 'grep -qx "GraphicsBackend = 0 (OPENGL)" "$T/mine/ppsspp.ini"'
ck "user's inflight kept" 'grep -qx "InflightFrames = 1" "$T/mine/ppsspp.ini"'
# Defaults 3 runs once: a later change back to False stays.
sed -i 's/^LowLatencyPresent = .*/LowLatencyPresent = False/' "$T/mine/ppsspp.ini"
run "$T/mine"
ck "applied only once" 'grep -qx "LowLatencyPresent = False" "$T/mine/ppsspp.ini"'

[ "$FAIL" = 0 ] && echo "[PASS] ppsspp standalone defaults"
exit "$FAIL"
