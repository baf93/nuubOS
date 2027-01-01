################################################################################
#
# libretro-arqatr
#
################################################################################

# arqATR: Atari 2600, 5200, 7800, Lynx and the 8-bit computers
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQATR_VERSION = bc4bdd44b6f04f1e4641f825d354ad6c6fd67211
LIBRETRO_ARQATR_SITE = $(call github,Arqulation,arqATR,$(LIBRETRO_ARQATR_VERSION))
LIBRETRO_ARQATR_LICENSE = GPL-2.0, AltirraBASIC, AltirraOS
LIBRETRO_ARQATR_LICENSE_FILES = LICENSE LICENSES/AltirraBASIC.txt LICENSES/AltirraOS.txt
LIBRETRO_ARQATR_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQATR_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQATR_ARQULATORS = 35f32b23e4f87a937cf5c73b445849096279997d
LIBRETRO_ARQATR_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQATR_ARQULATORS).tar.gz

define LIBRETRO_ARQATR_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQATR_DL_DIR)/$(LIBRETRO_ARQATR_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQATR_POST_EXTRACT_HOOKS += LIBRETRO_ARQATR_EXTRACT_ARQULATORS

LIBRETRO_ARQATR_BUILD_OPTS = --target arq_atr_libretro

define LIBRETRO_ARQATR_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQATR_BUILDDIR)/arq_atr_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_atr_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_atr_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_atr_libretro.info
endef

$(eval $(cmake-package))
