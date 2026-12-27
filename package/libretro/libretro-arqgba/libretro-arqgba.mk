################################################################################
#
# libretro-arqgba
#
################################################################################

# arqGBA: Game Boy Advance, Game Boy and Game Boy Color, ARM64 recompiler
# (nightly 5, Discord request): an extra choice in Game/System Settings,
# never the default. Its shared parts are the arqulators git submodule,
# fetched at the commit this version names.
LIBRETRO_ARQGBA_VERSION = 06ce1ec11cfb9dccd05b7ca287f622b181f3310a
LIBRETRO_ARQGBA_SITE = $(call github,Arqulation,arqGBA,$(LIBRETRO_ARQGBA_VERSION))
LIBRETRO_ARQGBA_LICENSE = GPL-2.0, MPL-2.0 (parts from mGBA), MIT (parts from SameBoy)
LIBRETRO_ARQGBA_LICENSE_FILES = LICENSE LICENSES/MPL-2.0.txt LICENSES/SameBoy.txt
LIBRETRO_ARQGBA_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQGBA_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQGBA_ARQULATORS = ff0bf482daabb1fe4439c324e0b5d67ee6b1a89b
LIBRETRO_ARQGBA_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQGBA_ARQULATORS).tar.gz

define LIBRETRO_ARQGBA_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQGBA_DL_DIR)/$(LIBRETRO_ARQGBA_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQGBA_POST_EXTRACT_HOOKS += LIBRETRO_ARQGBA_EXTRACT_ARQULATORS

LIBRETRO_ARQGBA_BUILD_OPTS = --target arq_gba_libretro

define LIBRETRO_ARQGBA_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQGBA_BUILDDIR)/arq_gba_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_gba_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_gba_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_gba_libretro.info
endef

$(eval $(cmake-package))
