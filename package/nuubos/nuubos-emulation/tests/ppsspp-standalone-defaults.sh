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
    -e "s|/usr/share/nuubos/emulation/standalone/ppsspp-controls.ini|$SRC/controls.ini|" \
    "$SRC/ppsspp-standalone.sh" > "$T/w.sh"
run() { NUUBOS_CONFIG="$1" NUUBOS_SAVES="$T/saves" sh "$T/w.sh" game.iso; }

# New user: the seed, with every marker.
run "$T/new"
ck "seeded" 'cmp -s "$T/new/ppsspp.ini" "$SRC/ppsspp.ini"'
ck "seed has the low latency defaults" 'grep -qx "LowLatencyPresent = True" "$T/new/ppsspp.ini" && grep -qx "InflightFrames = 2" "$T/new/ppsspp.ini"'
ck "markers" '[ -f "$T/new/.nuubos-defaults-1" ] && [ -f "$T/new/.nuubos-defaults-2" ] && [ -f "$T/new/.nuubos-defaults-3" ] && [ -f "$T/new/.nuubos-defaults-5" ]'

# Existing user before defaults 3: still at PPSSPP's values or missing.
mkdir -p "$T/old"
printf '[General]\nX = 1\n[Graphics]\nGraphicsBackend = 0 (OPENGL)\nInflightFrames = 3\n[Sound]\nAutoAudioDevice = True\n' > "$T/old/ppsspp.ini"
: > "$T/old/.nuubos-defaults-1"
run "$T/old"
ck "backend to Vulkan" 'grep -qx "GraphicsBackend = 3 (VULKAN)" "$T/old/ppsspp.ini"'
ck "missing line added in [Graphics]" '[ "$(sed -n "/^\[Graphics\]/,/^\[/p" "$T/old/ppsspp.ini" | grep -cx "LowLatencyPresent = True")" = 1 ]'
ck "vertex shaders per kind of draw" 'grep -qx "UberShaderVertex = False" "$T/old/ppsspp.ini"'
ck "default value moved" 'grep -qx "InflightFrames = 2" "$T/old/ppsspp.ini"'

ck "the sound card is PipeWire's to choose" 'grep -qx "AutoAudioDevice = False" "$T/old/ppsspp.ini" && grep -qx "AutoAudioDevice = False" "$T/new/ppsspp.ini"'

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

# Settings lost (PPSSPP's own defaults in every key, markers there): the
# seed's values again, the rest stays. An empty file: the seed.
mkdir -p "$T/lost" "$T/empty"
printf '\357\273\277[General]\nFirstRun = False\nRunCount = 3\nCheckForNewVersion = True\n[Graphics]\nGraphicsBackend = 0 (OPENGL)\nFrameSkip = 0\nAutoFrameSkip = False\nLowLatencyPresent = False\nInflightFrames = 3\nUberShaderVertex = True\n[Sound]\nAudioSyncMode = 1\nFillAudioGaps = True\nAutoAudioDevice = True\n' > "$T/lost/ppsspp.ini"
: > "$T/empty/ppsspp.ini"
for n in 1 2 3 4 5 6; do : > "$T/lost/.nuubos-defaults-$n"; : > "$T/empty/.nuubos-defaults-$n"; done
run "$T/lost"
for line in "GraphicsBackend = 3 (VULKAN)" "FrameSkip = 1" "AutoFrameSkip = True" "LowLatencyPresent = True" "InflightFrames = 2" "UberShaderVertex = False" "AudioSyncMode = 0" "AutoAudioDevice = False" "RunCount = 3"; do
	ck "lost settings: $line" 'grep -qx "$line" "$T/lost/ppsspp.ini"'
done
ck "nothing left behind" '[ ! -e "$T/lost/.seed.sed" ]'
run "$T/empty"
ck "empty file seeded" 'cmp -s "$T/empty/ppsspp.ini" "$SRC/ppsspp.ini"'

# L and R: the seed for who has no map, PPSSPP's wrong default corrected
# once (its file starts with a BOM), a user's own mapping stays.
ck "controls seeded" 'cmp -s "$T/new/controls.ini" "$SRC/controls.ini" && cmp -s "$T/old/controls.ini" "$SRC/controls.ini"'
mkdir -p "$T/lr" "$T/own"
sed -e '1s/^/\xef\xbb\xbf/' -e 's/10-193$/10-194/' -e 's/10-192$/10-195/' "$SRC/controls.ini" > "$T/lr/controls.ini"
run "$T/lr"
ck "L and R corrected" 'grep -qx "L = 1-45,10-193" "$T/lr/controls.ini" && grep -qx "R = 1-51,10-192" "$T/lr/controls.ini"'
sed -i 's/^L = .*/L = 1-45,10-194/' "$T/lr/controls.ini"
run "$T/lr"
ck "L and R corrected only once" 'grep -qx "L = 1-45,10-194" "$T/lr/controls.ini"'
printf '[ControlMapping]\nL = 10-188\nR = 1-51,10-195,10-103\n' > "$T/own/controls.ini"
cp "$T/own/controls.ini" "$T/own.before"
run "$T/own"
ck "user's own mapping kept" 'cmp -s "$T/own/controls.ini" "$T/own.before"'

[ "$FAIL" = 0 ] && echo "[PASS] ppsspp standalone defaults"
exit "$FAIL"
