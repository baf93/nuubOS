#!/usr/bin/env bash
# From pc-run.py (sh:): RetroArch of pc-build-ra.sh with the made-up game on nuubUI's screen for $1 seconds.
# Commands (MENU_TOGGLE...) go to $OUT/ra.in. Extra settings: RA_CFG="key = value;..."; another core and game: PC_LIB, PC_ROM
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; RA="$ROOT/output/minimal/retroarch"; H="$TMP/ra"; mkdir -p "$H"; cd "$H"
cat > cfg <<C
video_driver = "wayland_shm"
video_fullscreen = "true"
menu_driver = "rgui"
input_driver = "wayland"
input_joypad_driver = "null"
audio_driver = "null"
stdin_cmd_enable = "true"
pause_nonactive = "false"
config_save_on_exit = "false"
video_shader_enable = "false"
savestate_thumbnail_enable = "true"
savestate_directory = "$H"
screenshot_directory = "$OUT"
libretro_info_path = "$H"
C
tr ';' '\n' <<<"${RA_CFG:-}" >> cfg
rm -f "$OUT/ra.in"; mkfifo "$OUT/ra.in"
( [ -z "${PC_CGROUP:-}" ] || echo "$BASHPID" > "$PC_CGROUP/cgroup.procs"
  XDG_RUNTIME_DIR="$TMP/run/nuubos/wayland-runtime" WAYLAND_DISPLAY=wayland-0 HOME="$H" XDG_CONFIG_HOME="$H" \
	timeout "$1" python3 -c 'import os, sys; os.dup2(os.open(sys.argv[1], os.O_RDWR | os.O_NONBLOCK), 0); os.execvp(sys.argv[2], sys.argv[2:])' "$OUT/ra.in" \
	${RA_WRAP:-} "${PC_RA:-$RA/retroarch}" -v -c cfg -L "${PC_LIB:-$ROOT/output/minimal/pc/core.so}" ${PC_ROM:+"$PC_ROM"} >"$OUT/ra.log" 2>&1; cp "$H"/*.png "$OUT"/ 2>/dev/null ) &
