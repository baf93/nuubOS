#!/bin/sh
# nuubOS: the standalone PPSSPP as nuubos-emud starts it (emud passes the
# game and the NUUBOS_* folders, docs/dev/emulation.md "Standalone
# emulators"). The memory stick is the user's PSP save folder, shared with
# the libretro core; PPSSPP's settings are the user's own.
set -u
config=${NUUBOS_CONFIG:?}
mkdir -p "$config" "${NUUBOS_SAVES:?}"
[ -f "$config/ppsspp.ini" ] || cp /usr/share/nuubos/emulation/standalone/ppsspp.ini "$config/ppsspp.ini"
export NUUBOS_PPSSPP_CONFIG="$config"
export NUUBOS_PPSSPP_MEMSTICK="$NUUBOS_SAVES"
export SDL_AUDIODRIVER=alsa
export SDL_VIDEODRIVER=wayland
set -- --fullscreen "$1"
[ -n "${NUUBOS_ENTRY_STATE:-}" ] && [ -f "$NUUBOS_ENTRY_STATE" ] && set -- "--state=$NUUBOS_ENTRY_STATE" "$@"
exec /usr/lib/ppsspp/PPSSPPSDL "$@"
