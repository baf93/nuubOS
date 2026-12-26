#!/bin/sh
# nuubOS: the standalone Flycast as nuubos-emud starts it (emud passes the
# game and the NUUBOS_* folders, docs/dev/emulation.md "Standalone
# emulators"). The memory cards are the libretro core's, in the BIOS folder;
# Flycast's settings are the user's own (emu.cfg). What nuubOS's settings
# choose is for the session only: Flycast never writes -config values back.
set -u
config=${NUUBOS_CONFIG:?}
mkdir -p "$config" "${NUUBOS_SAVES:?}" "${NUUBOS_BIOS:?}/dc"
if [ ! -f "$config/emu.cfg" ]; then
	cp /usr/share/nuubos/emulation/standalone/flycast-emu.cfg "$config/emu.cfg"
	# The console's language: the user's.
	case "${NUUBOS_LANGUAGE:-en}" in
	ja) n=0 ;; de) n=2 ;; fr) n=3 ;; es*) n=4 ;; it) n=5 ;; *) n=1 ;;
	esac
	case "${NUUBOS_LANGUAGE:-en}" in
	pt-br) ui=pt_BR ;; zh-cn) ui=zh_CN ;; zh-tw) ui=zh_TW ;; es-419) ui=es ;; *) ui=${NUUBOS_LANGUAGE:-en} ;;
	esac
	sed -i "s/^\[config\]\$/&\nDreamcast.Language = $n\nUILanguage = $ui/" "$config/emu.cfg"
fi
set_for_session()
{
	set="${set:+$set,}config:$1=$2"
}
set=
case "${NUUBOS_RESOLUTION:-}" in
1x) set_for_session rend.Resolution 480 ;;
2x) set_for_session rend.Resolution 960 ;;
esac
case "${NUUBOS_FRAMESKIP:-}" in
off) set_for_session pvr.AutoSkipFrame 0 ;;
auto) set_for_session pvr.AutoSkipFrame 1 ;;
max) set_for_session pvr.AutoSkipFrame 2 ;;
esac
# Emulation Accuracy: translucent polygons sorted per triangle or per strip.
case "${NUUBOS_ACCURACY:-}" in
accurate) set_for_session rend.PerStripSorting no ;;
fast) set_for_session rend.PerStripSorting yes ;;
esac
[ "${NUUBOS_PICTURE_INTEGER:-0}" = 1 ] && set_for_session rend.IntegerScale yes
case "${NUUBOS_PICTURE_FILTER:-}" in
pixel) set_for_session rend.LinearInterpolation no ;;
sharp|crt|grid|smooth) set_for_session rend.LinearInterpolation yes ;;
esac
export SDL_AUDIODRIVER=alsa SDL_VIDEODRIVER=wayland
# PanVK on the Mali-G31 (Bifrost): not conformant, so opt-in; index bounds
# on the CPU (Mesa patch 0012).
export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 PANVK_CPU_INDEX_BOUNDS=1
[ -n "$set" ] && exec /usr/lib/flycast/flycast -config "$set" "$1"
exec /usr/lib/flycast/flycast "$1"
