################################################################################
#
# ppsspp-standalone
#
################################################################################

# PPSSPP's own SDL frontend (docs/dev/emulation.md "Standalone emulators").
# The same release and source archive as libretro-ppsspp (no second
# download), the same H700 patches (0001-0003, 0006: links to
# libretro-ppsspp's) and 0010, the stdin control by nuubos-emud. Its
# assets are libretro-ppsspp's copy in the image (same release).
PPSSPP_STANDALONE_VERSION = $(LIBRETRO_PPSSPP_VERSION)
PPSSPP_STANDALONE_SITE = $(LIBRETRO_PPSSPP_SITE)
PPSSPP_STANDALONE_SITE_METHOD = git
PPSSPP_STANDALONE_GIT_SUBMODULES = YES
PPSSPP_STANDALONE_DL_SUBDIR = libretro-ppsspp
PPSSPP_STANDALONE_SOURCE = libretro-ppsspp-$(PPSSPP_STANDALONE_VERSION)-git4.tar.gz
PPSSPP_STANDALONE_LICENSE = GPL-2.0+
PPSSPP_STANDALONE_LICENSE_FILES = LICENSE.TXT
PPSSPP_STANDALONE_DEPENDENCIES = sdl3 sdl3_ttf libgles libegl libretro-ppsspp wayland
PPSSPP_STANDALONE_SUPPORTS_IN_SOURCE_BUILD = NO
PPSSPP_STANDALONE_CONF_OPTS = \
	-DCMAKE_BUILD_TYPE=Release \
	-DLIBRETRO=OFF -DUSING_GLES2=ON -DUSING_EGL=OFF -DUSING_FBDEV=OFF \
	-DUSING_X11_VULKAN=OFF -DVULKAN=ON -DUSE_WAYLAND_WSI=ON \
	-DUSE_VULKAN_DISPLAY_KHR=OFF -DUSING_QT_UI=OFF \
	-DUSE_DISCORD=OFF -DUSE_MINIUPNPC=OFF -DUSE_SYSTEM_FFMPEG=OFF \
	-DUSE_FFMPEG=ON -DHEADLESS=OFF -DUNITTEST=OFF -DSIMULATOR=OFF \
	-DUSE_SYSTEM_LIBZIP=OFF -DUSE_SYSTEM_ZSTD=OFF -DUSE_SYSTEM_SNAPPY=OFF \
	-DUSE_SYSTEM_LIBPNG=OFF -DUSE_CCACHE=OFF \
	-DBUILD_SHARED_LIBS=OFF
PPSSPP_STANDALONE_POST_EXTRACT_HOOKS += LIBRETRO_PPSSPP_TRIM

# The bezel's code, one for RetroArch and the standalone emulators.
define PPSSPP_STANDALONE_BEZEL
	cp $(PPSSPP_STANDALONE_PKGDIR)/../common/nuubos_bezel_render.h $(@D)/UI/
endef
PPSSPP_STANDALONE_POST_EXTRACT_HOOKS += PPSSPP_STANDALONE_BEZEL

define PPSSPP_STANDALONE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(PPSSPP_STANDALONE_BUILDDIR)/PPSSPPSDL \
		$(TARGET_DIR)/usr/lib/ppsspp/PPSSPPSDL
	ln -sfn /usr/share/nuubos/emulation/system/PPSSPP $(TARGET_DIR)/usr/lib/ppsspp/assets
	$(INSTALL) -D -m 0755 $(PPSSPP_STANDALONE_PKGDIR)/ppsspp-standalone.sh \
		$(TARGET_DIR)/usr/lib/nuubos/standalone/ppsspp_standalone
	$(INSTALL) -D -m 0644 $(PPSSPP_STANDALONE_PKGDIR)/ppsspp_standalone.info \
		$(TARGET_DIR)/usr/share/nuubos/emulation/standalone/ppsspp_standalone.info
	$(INSTALL) -D -m 0644 $(PPSSPP_STANDALONE_PKGDIR)/ppsspp.ini \
		$(TARGET_DIR)/usr/share/nuubos/emulation/standalone/ppsspp.ini
	$(INSTALL) -D -m 0644 $(PPSSPP_STANDALONE_PKGDIR)/controls.ini \
		$(TARGET_DIR)/usr/share/nuubos/emulation/standalone/ppsspp-controls.ini
endef

$(eval $(cmake-package))

# EVALUATION 4.12 (Vulkan/PanVK, beacon nightly 4): SDL2 with its Vulkan
# window support (it only dlopens libvulkan; Buildroot turns it off). Goes
# with the defconfig's Vulkan block; remove both if the evaluation says no.
ifeq ($(BR2_PACKAGE_VULKAN_LOADER),y)
SDL2_CONF_OPTS += --enable-video-vulkan
endif

# SDL3 (only PPSSPP uses it): Vulkan windows, and ALSA named, which Buildroot
# leaves to what happens to be built already.
SDL3_DEPENDENCIES += alsa-lib
SDL3_CONF_OPTS += -DSDL_VULKAN=ON -DSDL_ALSA=ON -DSDL_PIPEWIRE=OFF
