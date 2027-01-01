# title: Fixes that live in upstream sources are still there: Flycast overlays in both renderers, Saturn BIOS, streamed textures, NES borders
# level: nightly
# layer: H
# timeout: 120
# Bugs whose test needs a commercial game or a BIOS: what fixed them must not
# get lost in an update (or, as Tokyo Xtreme Racer 2's HUD, exist for the
# renderer that is no longer the default).
cd "$REPO"
fly="package/libretro/libretro-flycast"
for f in core/rend/gles/gles.c core/rend/vulkan/shaders/position.glsl core/rend/vulkan/raster_spv.inc; do
    check "Flycast: overlays at a huge 1/w, $f (Discord 1583484462706983005)" bash -c "sed -n '\\|^+++ b/$f|,/^--- /p' $fly/*.patch | grep -q '^+.*\(32768.0\|module TRI_VERT\)'"
done
# The performance overlay's dark outline was red (COLOR_ABGR where the font
# drivers read RGBA; seen 2026-12-26, in every nightly with Vulkan).
check "RetroArch: the overlay's outline is dark" bash -c "! grep -q 'dark.color.*COLOR_ABGR' package/libretro/retroarch/*.patch"
# One bezel for RetroArch and the standalone emulators: the shared copy is
# what RetroArch's patches make.
r="output/h700/build/retroarch-$(sed -n 's/^RETROARCH_VERSION = v\{0,1\}//p' package/libretro/retroarch/retroarch.mk)/gfx/drivers/nuubos_bezel.h"
if [ -f "$r" ]; then
    check "standalone emulators: RetroArch's bezel" bash -c "grep -v '^#include <\(boolean\|formats/image\).h>' $r | cmp -s - package/emulators/common/nuubos_bezel_render.h"
fi
v="$(sed -n 's/^LIBRETRO_FLYCAST_VERSION = //p' $fly/libretro-flycast.mk)"
b="output/h700/build/libretro-flycast-$v"
if [ -f "$b/tools/rend/kernels_spv.sh" ]; then
    check "Flycast: the compiled Vulkan shaders are their sources'" sh "$b/tools/rend/kernels_spv.sh" check
fi
m="$(sed -n 's/^BR2_PACKAGE_MESA3D_VERSION="\(.*\)"/\1/p' output/h700/.config)"
[ -n "$m" ] || m="$(ls patches/packages/mesa3d | sort -V | tail -n1)"
check "Mesa $m: streamed textures that go linear fit (videos 1480 wide, GitHub #35)" bash -c "grep -lq 'linear' patches/packages/mesa3d/$m/0011-panfrost-larger-bo*.patch"
# The 3DS's RGBA5551 textures (Pocket Native with Vulkan): without these two
# the GPU stops in the middle of a picture (2027-01-01). In an update they may
# be in Mesa itself: look at the built source first.
mf="output/h700/build/mesa3d-$m/src/panfrost/lib/pan_format.c"
[ -f "$mf" ] || mf="$(grep -l '^+ *FMT(A1B5G5R5_UNORM' patches/packages/mesa3d/$m/*.patch | head -n1)"
for k in A1B5G5R5 A1R5G5B5; do
    check "Mesa $m: $k textures have a format" bash -c "[ -n '$mf' ] && grep -qE '^\+? *FMT\(${k}_UNORM,' '$mf'"
done
check "Saturn: the US/EU BIOS under the usual name is accepted (GitHub #43)" grep -qx 'md5|saturn_bios.bin|3240872c70984b6cbfda1586cab68dbe' package/nuubos/nuubos-emulation/src/bios.conf
for k in fceumm_overscan_h_left fceumm_overscan_h_right nestopia_overscan_h_left nestopia_overscan_h_right; do
    check "NES: $k 8 for new and for existing users" bash -c "grep -qx '$k = \"8\"' package/nuubos/nuubos-emulation/src/retroarch-core-options.cfg && grep -q '|$k|0|8' package/nuubos/nuubos-emulation/src/core-option-updates.conf"
done
# The ARQ emulators are choices, never what a system starts with
# (maintainer, 2026-12-27 and 2027-01-01): each comes after another one.
check "ARQ emulators: never the first choice of a system" bash -c "! grep -E '^[a-z0-9_]+\\|arq_' package/nuubos/nuubos-emulation/src/cores.conf"
# RG35XX SP, Plus, H, 2024: lines at the wake (Discord 1587792995397279854).
# The NV3052C wants 120 ms from Sleep In to the power cut, and from its reset
# to Sleep Out.
pf="$(ls -d output/h700/build/linux-7*/drivers/gpu/drm/panel/panel-newvision-nv3052c.c 2>/dev/null | sort -V | tail -n1)"
if [ -n "$pf" ]; then
    check "Panel NV3052C: it empties itself before its power goes" bash -c "sed -n '/^static int nv3052c_unprepare/,/^}/p' $pf | tr -d '\n' | grep -q 'ENTER_SLEEP_MODE.*msleep(120).*regulator_disable'"
    check "Panel NV3052C: 120 ms from the reset to Sleep Out" bash -c "sed -n '/^static int nv3052c_prepare/,/^}/p' $pf | tr -d '\n' | grep -q 'msecs_to_jiffies(120).*msleep(jiffies_to_msecs(left)).*EXIT_SLEEP_MODE'"
fi
# The lid timer's text says what nuubos-systemd does (1 h since RC1, before 3).
h="$(sed -n 's/^#define LID_DEEP_AFTER_S (\([0-9]*\) \* 3600)$/\1/p' package/nuubos/nuubos-system/src/systemd.c)"
check "Lid closed: HyperSleep after ${h:-?} h, and every language says so" bash -c "[ -n '$h' ] && ! grep -h '^1495=' package/nuubos/nuubos-localization/src/i18n/*.lang | grep -vE '(^|[^0-9])$h([^0-9]|$)'"
# A patch that two packages share is a relative link: legal-info keeps it dead,
# the release needs the file (nightly 5: add-image.sh stopped there).
check "Legal-info: patches shared by two packages become files" python3 -I - "$REPO" <<'PY'
import importlib.util, os, sys, tempfile
repo = sys.argv[1]
spec = importlib.util.spec_from_file_location("ls", os.path.join(repo, "tools/ota/legal-sources.py"))
m = importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)
pkgdir = os.path.join(repo, "package/emulators/ppsspp-standalone")
links = [n for n in os.listdir(pkgdir) if os.path.islink(os.path.join(pkgdir, n))]
with tempfile.TemporaryDirectory() as d:
    for n in links:
        os.symlink(os.readlink(os.path.join(pkgdir, n)), os.path.join(d, n))
        assert os.path.isfile(m.real_file("ppsspp-standalone", os.path.join(d, n))), n
assert links
PY
qa_done
