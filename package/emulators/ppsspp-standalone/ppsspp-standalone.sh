#!/bin/sh
# nuubOS: the standalone PPSSPP as nuubos-emud starts it (emud passes the
# game and the NUUBOS_* folders, docs/dev/emulation.md "Standalone
# emulators"). The memory stick is the user's PSP save folder, shared with
# the libretro core; PPSSPP's settings are the user's own.
set -u
config=${NUUBOS_CONFIG:?}
mkdir -p "$config" "${NUUBOS_SAVES:?}"
# set_default KEY OLD NEW: KEY becomes NEW in [Graphics] if it is OLD or
# missing (PPSSPP writes only what it read or changed).
set_default()
{
	if grep -q "^$1 = " "$config/ppsspp.ini"; then
		sed -i "s/^$1 = $2\$/$1 = $3/" "$config/ppsspp.ini"
	else
		sed -i "/^\[Graphics\]\$/a $1 = $3" "$config/ppsspp.ini"
	fi
}
if [ -s "$config/ppsspp.ini" ]; then
	# Defaults added after the first seed, once (the user may change them
	# afterwards in PPSSPP's menu): smooth audio playback (beacon nightly 4;
	# the classic mode sped the sound up after every slowdown).
	if [ ! -f "$config/.nuubos-defaults-1" ]; then
		sed -i 's/^AudioSyncMode = .*/AudioSyncMode = 0/; s/^FillAudioGaps = .*/FillAudioGaps = True/' "$config/ppsspp.ini"
		: > "$config/.nuubos-defaults-1"
	fi
	# Vulkan (PanVK) instead of the old OpenGL default (beacon nightly 4):
	# only a backend still on that default moves, a user's choice stays.
	if [ ! -f "$config/.nuubos-defaults-2" ]; then
		sed -i 's/^GraphicsBackend = 0\( (OPENGL)\)\{0,1\}$/GraphicsBackend = 3 (VULKAN)/' "$config/ppsspp.ini"
		: > "$config/.nuubos-defaults-2"
	fi
	# Lower input latency (beacon nightly 4, docs/dev/input.md "PPSSPP
	# standalone"): mailbox presentation and two frames in flight, press to
	# picture 106 -> 50 ms, God of War unchanged. Only values still at
	# PPSSPP's defaults move (a missing line is PPSSPP's default too).
	if [ ! -f "$config/.nuubos-defaults-3" ]; then
		set_default "LowLatencyPresent" "False" "True"
		set_default "InflightFrames" "3" "2"
		: > "$config/.nuubos-defaults-3"
	fi
	# PipeWire moves the sound between the speaker, HDMI and Bluetooth;
	# PPSSPP on its own went straight to a card it had just seen.
	if [ ! -f "$config/.nuubos-defaults-5" ]; then
		sed -i 's/^AutoAudioDevice = .*/AutoAudioDevice = False/' "$config/ppsspp.ini"
		: > "$config/.nuubos-defaults-5"
	fi
	# Vertex shaders made for each kind of draw: the one for all is too heavy
	# for the G31 (beacon nightly 5; GTA, docs/dev/perf-power.md).
	if [ ! -f "$config/.nuubos-defaults-6" ]; then
		set_default "UberShaderVertex" "True" "False"
		: > "$config/.nuubos-defaults-6"
	fi
	# Settings lost: before patch 0011 (beacon nightly 5) a session ended
	# while PPSSPP wrote the file left it empty, and PPSSPP made a new one with
	# its own defaults: OpenGL, no GE thread, no frame skip (GTA at 80 % of its
	# speed; user, 2026-12-27). All of these together are never somebody's
	# choice: the seed's values come back, the rest of the file stays.
	if grep -q '^CheckForNewVersion = True' "$config/ppsspp.ini" &&
	   grep -q '^AudioSyncMode = 1' "$config/ppsspp.ini" &&
	   grep -q '^LowLatencyPresent = False' "$config/ppsspp.ini" &&
	   grep -q '^GraphicsBackend = 0' "$config/ppsspp.ini"; then
		sed -n 's/^\([A-Za-z]*\) = \(.*\)$/s~^\1 = .*~\1 = \2~/p' \
			/usr/share/nuubos/emulation/standalone/ppsspp.ini > "$config/.seed.sed"
		sed -i -f "$config/.seed.sed" "$config/ppsspp.ini"
		rm -f "$config/.seed.sed"
	fi
else
	cp /usr/share/nuubos/emulation/standalone/ppsspp.ini "$config/ppsspp.ini"
	: > "$config/.nuubos-defaults-1"
	: > "$config/.nuubos-defaults-2"
	: > "$config/.nuubos-defaults-3"
	: > "$config/.nuubos-defaults-5"
	: > "$config/.nuubos-defaults-6"
fi
# L and R (beacon nightly 5): PPSSPP's SDL pad sends the shoulders as
# buttons 193/192, its own default map waits for 194/195, so they did
# nothing. The seed has them right; a map still on that default is
# corrected once, a user's own mapping stays.
if [ ! -f "$config/controls.ini" ]; then
	cp /usr/share/nuubos/emulation/standalone/ppsspp-controls.ini "$config/controls.ini"
elif [ ! -f "$config/.nuubos-defaults-4" ]; then
	sed -i 's/^L = 1-45,10-194\(\r\{0,1\}\)$/L = 1-45,10-193\1/; s/^R = 1-51,10-195\(\r\{0,1\}\)$/R = 1-51,10-192\1/' "$config/controls.ini"
fi
: > "$config/.nuubos-defaults-4"
export NUUBOS_PPSSPP_CONFIG="$config"
export NUUBOS_PPSSPP_MEMSTICK="$NUUBOS_SAVES"
export SDL_AUDIO_DRIVER=alsa
export SDL_VIDEO_DRIVER=wayland
# PanVK on the Mali-G31 (Bifrost): not conformant, so opt-in; index
# bounds on the CPU (Mesa patch 0012). PPSSPP falls back to OpenGL by
# itself if Vulkan fails to start.
export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 PANVK_CPU_INDEX_BOUNDS=1
set -- --fullscreen "$1"
[ -n "${NUUBOS_ENTRY_STATE:-}" ] && [ -f "$NUUBOS_ENTRY_STATE" ] && set -- "--state=$NUUBOS_ENTRY_STATE" "$@"
exec /usr/lib/ppsspp/PPSSPPSDL "$@"
