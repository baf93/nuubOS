#!/bin/bash
#
# SPDX-License-Identifier: GPL-3.0+
#
# BASH_ENV for port sessions (set by nuubos-portsd). PortMaster launchers
# export graphics hints *after* mod_nuubOS.txt, which is sourced too early to
# help. Declaring these two names readonly without a value lets the launcher
# continue while its late exports fail; children inherit neither variable.
# The SDL3 -> SDL2 shim only uses SDL2's Wayland backend when hinted, instead
# of letting Mesa pick surfaceless EGL configs it cannot satisfy.

readonly EGL_PLATFORM
readonly SDL_RENDER_DRIVER

# Only the SDL3->SDL2 shim is forced onto Wayland. Native SDL2 ports get the
# hint from PortMaster's own mod_nuubOS.txt; keep SDL_VIDEODRIVER writable and
# do not add Wayland scaling or S3TC decompression here (see the 2026-11-26
# regression note in docs/dev/thin-shim-gl-implementacion.md).
export SDL3SHIM_SDL2_VIDEODRIVER=wayland
readonly SDL3SHIM_SDL2_VIDEODRIVER

# Universal Desktop GL -> GLES thin shim. The bare SONAME is resolved by each
# ABI's own ld.so: /usr/lib on aarch64, /usr/lib/arm-linux-gnueabihf on armhf
# (also /usr/lib32 for older launchers). It absorbs the old Mono/LLVM fix and
# redirects PortMaster's bundled gl4es to Mesa GLES (its desktop GL path drew
# a black window on nuubOS); native GLES programs stay untouched. Nested bash
# shells re-read BASH_ENV, so never add the preload twice. BASH_ENV is only
# set for game sessions.
case ":${LD_PRELOAD:-}:" in
  *libgl_nuubos_shim.so*) ;;
  *) export LD_PRELOAD="libgl_nuubos_shim.so${LD_PRELOAD:+:$LD_PRELOAD}" ;;
esac

# Ports whose launcher points SDL at gl4es although the program renders on
# GLES by itself: the gl4es request switches the shim to its desktop GL
# identity, and doukutsu-rs then draws nothing (black window, 2026-12-12;
# fine on GLES). Keep the shim's gl4es redirect, without the desktop identity.
case "${0##*/}" in
  [Dd]oukutsu*) export NUUBOS_SHIM_DESKTOP_GL=0 ;;
esac
# Pyxel (every port on its runtime) asks for desktop GL 2.1 first and takes
# GLES if refused: through the shim the picture stays black (Megaball,
# 2026-12-25), on GLES it is right.
if [ -z "${NUUBOS_SHIM_DESKTOP_GL:-}" ] && grep -q '^runtime="pyxel_' "$0" 2>/dev/null; then
  export NUUBOS_SHIM_DESKTOP_GL=0
fi
# Java ports on GLFW (libGDX: Shattered Pixel Dungeon, 2026-12-28) ask for
# desktop GL and draw nothing through the shim's desktop identity either. Their
# launchers empty WAYLAND_DISPLAY (put back by the shim); SDL ones such as
# Mindustry do not and keep the default.
if [ -z "${NUUBOS_SHIM_DESKTOP_GL:-}" ] && grep -q '^java_runtime=' "$0" 2>/dev/null &&
   grep -q 'WAYLAND_DISPLAY= ' "$0" 2>/dev/null; then
  export NUUBOS_SHIM_DESKTOP_GL=0
fi
# Pocket Native started as a port (its app, or a game's launcher, in
# roms/ports): its "GPU driver: System" is nuubOS's Vulkan, which answers on
# this GPU only when asked to (Discord leak, 2027-01-01: "Vulkan failed to
# start"). The same settings as emulators/pocketnative/launch.sh, minus the
# driver: that one stays the choice of Pocket Native's menu. Only for its own
# engine/run, other ports keep OpenGL ES.
case "$0" in
  */engine/run)
    if [ -x "${0%/run}/pocket-native" ]; then
      export PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1 PANVK_CPU_INDEX_BOUNDS=1 PANVK_COMPILE_ONCE=1
    fi ;;
esac
