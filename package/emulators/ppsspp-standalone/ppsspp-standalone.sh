#!/bin/sh
# nuubOS: the standalone PPSSPP as nuubos-emud starts it (emud passes the
# game and the NUUBOS_* folders, docs/dev/emulation.md "Standalone
# emulators"). The memory stick is the user's PSP save folder, shared with
# the libretro core; PPSSPP's settings are the user's own.
set -u
config=${NUUBOS_CONFIG:?}
mkdir -p "$config" "${NUUBOS_SAVES:?}"
if [ -f "$config/ppsspp.ini" ]; then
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
else
	cp /usr/share/nuubos/emulation/standalone/ppsspp.ini "$config/ppsspp.ini"
	: > "$config/.nuubos-defaults-1"
	: > "$config/.nuubos-defaults-2"
fi
export NUUBOS_PPSSPP_CONFIG="$config"
export NUUBOS_PPSSPP_MEMSTICK="$NUUBOS_SAVES"
export SDL_AUDIODRIVER=alsa
export SDL_VIDEODRIVER=wayland
# PanVK on the Mali-G31 (Bifrost): not conformant, so opt-in; index
# bounds on the CPU (Mesa patch 0012). PPSSPP falls back to OpenGL by
# itself if Vulkan fails to start.
export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 PANVK_CPU_INDEX_BOUNDS=1
set -- --fullscreen "$1"
[ -n "${NUUBOS_ENTRY_STATE:-}" ] && [ -f "$NUUBOS_ENTRY_STATE" ] && set -- "--state=$NUUBOS_ENTRY_STATE" "$@"
exec /usr/lib/ppsspp/PPSSPPSDL "$@"
