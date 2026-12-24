#!/usr/bin/env bash
# RetroArch as on a console without a GPU, for this PC (pc-ra.sh runs it):
# the package's patches, no EGL. usage: pc-build-ra.sh MAIN_TREE
set -eu
MAIN="$(cd "$1" && pwd)"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; D="$ROOT/output/minimal/retroarch"
if [ ! -x "$D/configure" ]; then
	mkdir -p "$D"; tar xzf "$MAIN"/dl/retroarch/retroarch-*.tar.gz -C "$D" --strip-components=1
	for p in "$ROOT"/package/libretro/retroarch/*.patch; do patch -s -d "$D" -p1 < "$p"; done
fi
cd "$D"
[ -f config.mk ] || ./configure --disable-{x11,xrandr,xinerama,xscrnsaver,xi2,xvideo,xshm,libdecor,egl,opengl,opengles,opengl1,vulkan,kms,vg,cg,slang,glslang,spirv_cross,sdl,sdl2,qt,ffmpeg,mpv,libusb,alsa,tinyalsa,pulse,jack,oss,al,pipewire,freetype,networking,discord,v4l2,caca,sixel,videoprocessor,cdrom,systemd,dbus,update_assets} --enable-wayland --enable-udev --enable-threads
nice -n 19 make -j4
gcc -O2 -Wall -Wextra -shared -fPIC -Ilibretro-common/include -o "$ROOT/output/minimal/pc/core.so" "$ROOT/proto/minimal/pc-core.c"
