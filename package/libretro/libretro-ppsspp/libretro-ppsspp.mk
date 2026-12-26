################################################################################
#
# libretro-ppsspp
#
################################################################################

# PPSSPP (PlayStation Portable) libretro core, GLES and Vulkan (the frontend
# picks: Vulkan in nuubOS sessions since 2026-12-21), aarch64 JIT. Tagged
# release with its submodules (bundled FFmpeg for PSP video/audio). Part of
# the default H700 core matrix (package/libretro/README.md). The Wayland WSI
# is needed by the libretro Vulkan path too: the core gets its graphics
# queue in VulkanContext::InitSurface(), only called for a compiled WSI
# platform (libretro_vulkan.cpp hands it RetroArch's surface); without one
# the queue stayed NULL and RetroArch crashed in its first vkQueueSubmit.
LIBRETRO_PPSSPP_VERSION = v2.0.2
LIBRETRO_PPSSPP_SITE = https://github.com/hrydgard/ppsspp.git
LIBRETRO_PPSSPP_SITE_METHOD = git
LIBRETRO_PPSSPP_GIT_SUBMODULES = YES
LIBRETRO_PPSSPP_LICENSE = GPL-2.0+
LIBRETRO_PPSSPP_LICENSE_FILES = LICENSE.TXT
LIBRETRO_PPSSPP_DEPENDENCIES = libgles libegl libretro-core-info wayland
LIBRETRO_PPSSPP_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_PPSSPP_CONF_OPTS = \
	-DLIBRETRO=ON -DUSING_GLES2=ON -DUSING_EGL=OFF -DUSING_FBDEV=OFF \
	-DUSING_X11_VULKAN=OFF -DVULKAN=ON -DUSE_WAYLAND_WSI=ON \
	-DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF -DUSE_SYSTEM_FFMPEG=OFF \
	-DUSE_FFMPEG=ON -DHEADLESS=OFF -DUNITTEST=OFF -DSIMULATOR=OFF \
	-DUSE_SYSTEM_LIBZIP=OFF -DUSE_SYSTEM_ZSTD=OFF -DUSE_SYSTEM_SNAPPY=OFF \
	-DUSE_SYSTEM_LIBPNG=OFF -DUSE_SYSTEM_LIBSDL2=OFF \
	-DBUILD_SHARED_LIBS=OFF

# 2 GB of FFmpeg for other systems and of tests, not built (both packages).
define LIBRETRO_PPSSPP_TRIM
	cd $(@D) && rm -rf pspautotests frametests ios SDL/macOS \
		ffmpeg/Windows ffmpeg/Windows10 ffmpeg/android ffmpeg/ios \
		ffmpeg/macosx ffmpeg/wiiu
endef
LIBRETRO_PPSSPP_POST_EXTRACT_HOOKS += LIBRETRO_PPSSPP_TRIM

# Bundled as PPSSPP-nuubOS (ppsspp_nuubos): patches 0001-0003 are H700
# (Mali-G31) performance work (README "Patched cores"); upstream PPSSPP
# remains a download. The core loads its fonts/UI atlas from
# <system>/PPSSPP: shipped here and copied into /userdata/bios by
# nuubos-emud when missing.
define LIBRETRO_PPSSPP_INSTALL_TARGET_CMDS
	$(call LIBRETRO_NUUBOS_CORE_INSTALL,ppsspp,ppsspp_nuubos,$(LIBRETRO_PPSSPP_BUILDDIR)/lib/ppsspp_libretro.so)
	rm -rf $(TARGET_DIR)/usr/share/nuubos/emulation/system/PPSSPP
	mkdir -p $(TARGET_DIR)/usr/share/nuubos/emulation/system/PPSSPP
	cp -a $(@D)/assets/. $(TARGET_DIR)/usr/share/nuubos/emulation/system/PPSSPP/
endef

$(eval $(cmake-package))
