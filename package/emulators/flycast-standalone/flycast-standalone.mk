################################################################################
#
# flycast-standalone
#
################################################################################

# Flycast with its own window (docs/dev/emulation.md "Standalone emulators"):
# Dreamcast, NAOMI and Atomiswave since beacon nightly 5; the libretro core
# (libretro-flycast) stays for netplay, RetroAchievements and old states.
# Patches 0001-0008 are the RK3326 work of github.com/lcdyk0517/
# 3326_cores_builds; 0010 hooks in nuubos/nuubos_control.cpp, the stdin
# control by nuubos-emud, with the bezel, overlay and picture settings.
FLYCAST_STANDALONE_VERSION = v2.7
FLYCAST_STANDALONE_SITE = https://github.com/flyinghead/flycast.git
FLYCAST_STANDALONE_SITE_METHOD = git
FLYCAST_STANDALONE_GIT_SUBMODULES = YES
FLYCAST_STANDALONE_LICENSE = GPL-2.0+, LGPL-2.1 (SoundTouch)
FLYCAST_STANDALONE_LICENSE_FILES = LICENSE
FLYCAST_STANDALONE_SUPPORTS_IN_SOURCE_BUILD = NO
FLYCAST_STANDALONE_DEPENDENCIES = alsa-lib libcurl libpng sdl2 udev zlib

# The time stretching of patch 0001's ALSA output.
FLYCAST_STANDALONE_SOUNDTOUCH = b281fda49645c158c2085e1f2e0c3b82c84379ac
FLYCAST_STANDALONE_EXTRA_DOWNLOADS = \
	https://github.com/stenzek/soundtouch/archive/$(FLYCAST_STANDALONE_SOUNDTOUCH).tar.gz

define FLYCAST_STANDALONE_SOURCES
	mkdir -p $(@D)/core/deps/soundtouch
	$(TAR) -xf $(FLYCAST_STANDALONE_DL_DIR)/$(FLYCAST_STANDALONE_SOUNDTOUCH).tar.gz \
		--strip-components=1 -C $(@D)/core/deps/soundtouch
endef
FLYCAST_STANDALONE_POST_EXTRACT_HOOKS += FLYCAST_STANDALONE_SOURCES

# Copied at every build, so that -rebuild sees our changes.
define FLYCAST_STANDALONE_OURS
	cp $(FLYCAST_STANDALONE_PKGDIR)/nuubos/nuubos_* \
		$(FLYCAST_STANDALONE_PKGDIR)/../common/nuubos_bezel_render.h $(@D)/core/ui/
endef
FLYCAST_STANDALONE_PRE_BUILD_HOOKS += FLYCAST_STANDALONE_OURS

# The RK3326 recipe's clang, ThinLTO and profile were 1 % faster than GCC
# here (Crazy Taxi 48.1 / 47.6 fps, 2026-12-26): not worth a second toolchain.
FLYCAST_STANDALONE_CFLAGS = \
	$(TARGET_CFLAGS) -O3 -mcpu=cortex-a53+crc -mno-outline-atomics -fno-plt -fno-strict-aliasing
FLYCAST_STANDALONE_CONF_OPTS = \
	-DCMAKE_BUILD_TYPE=Release \
	-DCMAKE_C_FLAGS="$(FLYCAST_STANDALONE_CFLAGS)" \
	-DCMAKE_CXX_FLAGS="$(FLYCAST_STANDALONE_CFLAGS)" \
	-DCMAKE_C_FLAGS_RELEASE=-DNDEBUG -DCMAKE_CXX_FLAGS_RELEASE=-DNDEBUG \
	-DLIBRETRO=OFF -DUSE_GLES=ON -DUSE_GLES2=OFF -DUSE_VULKAN=ON \
	-DUSE_OPENMP=OFF -DUSE_HOST_LIBZIP=OFF -DUSE_HOST_SDL=ON \
	-DUSE_BREAKPAD=OFF -DUSE_DISCORD=OFF -DUSE_LUA=OFF -DUSE_ALSA=ON \
	-DUSE_PULSEAUDIO=OFF -DUSE_LIBAO=OFF -DBUILD_SHARED_LIBS=OFF

define FLYCAST_STANDALONE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(FLYCAST_STANDALONE_BUILDDIR)/flycast \
		$(TARGET_DIR)/usr/lib/flycast/flycast
	$(INSTALL) -D -m 0755 $(FLYCAST_STANDALONE_PKGDIR)/flycast-standalone.sh \
		$(TARGET_DIR)/usr/lib/nuubos/standalone/flycast_standalone
	$(INSTALL) -D -m 0644 $(FLYCAST_STANDALONE_PKGDIR)/flycast_standalone.info \
		$(TARGET_DIR)/usr/share/nuubos/emulation/standalone/flycast_standalone.info
	$(INSTALL) -D -m 0644 $(FLYCAST_STANDALONE_PKGDIR)/emu.cfg \
		$(TARGET_DIR)/usr/share/nuubos/emulation/standalone/flycast-emu.cfg
endef

$(eval $(cmake-package))
