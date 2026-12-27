################################################################################
#
# libretro-arqnes
#
################################################################################

# arqNES: NES, Famicom and Famicom Disk System
# (nightly 5, Discord request): an extra choice in Game/System Settings,
# never the default. Its shared parts are the arqulators git submodule,
# fetched at the commit this version names.
LIBRETRO_ARQNES_VERSION = ba758178e6f9236c139aa7950931306d48d22386
LIBRETRO_ARQNES_SITE = $(call github,Arqulation,arqNES,$(LIBRETRO_ARQNES_VERSION))
LIBRETRO_ARQNES_LICENSE = GPL-2.0, MIT (emu2413)
LIBRETRO_ARQNES_LICENSE_FILES = LICENSE LICENSES/MIT.txt LICENSES/MIT-emu2413.txt
LIBRETRO_ARQNES_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQNES_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQNES_ARQULATORS = b7652e01d4c3431994eef2a0ceeafca44fa6f6a1
LIBRETRO_ARQNES_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQNES_ARQULATORS).tar.gz

define LIBRETRO_ARQNES_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQNES_DL_DIR)/$(LIBRETRO_ARQNES_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQNES_POST_EXTRACT_HOOKS += LIBRETRO_ARQNES_EXTRACT_ARQULATORS

LIBRETRO_ARQNES_BUILD_OPTS = --target arq_nes_libretro

define LIBRETRO_ARQNES_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQNES_BUILDDIR)/arq_nes_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_nes_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_nes_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_nes_libretro.info
endef

$(eval $(cmake-package))
