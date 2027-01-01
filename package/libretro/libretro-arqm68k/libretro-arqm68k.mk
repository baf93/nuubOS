################################################################################
#
# libretro-arqm68k
#
################################################################################

# arqM68K: Amiga, Atari ST and Sharp X68000
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
# Hard disk games (.lha) start with WHDLoad: PUAE has it inside, here it is a
# file, which emud copies to the BIOS folder.
LIBRETRO_ARQM68K_VERSION = 37c9d272b495935c537214ae65f1038a157029d9
LIBRETRO_ARQM68K_SITE = $(call github,Arqulation,arqM68K,$(LIBRETRO_ARQM68K_VERSION))
LIBRETRO_ARQM68K_LICENSE = GPL-2.0
LIBRETRO_ARQM68K_LICENSE_FILES = LICENSE
LIBRETRO_ARQM68K_DEPENDENCIES = zlib libretro-core-info libretro-puae
LIBRETRO_ARQM68K_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQM68K_ARQULATORS = 9bda58548bc84cbdd527f4e7de706f0b5b297288
LIBRETRO_ARQM68K_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQM68K_ARQULATORS).tar.gz

define LIBRETRO_ARQM68K_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQM68K_DL_DIR)/$(LIBRETRO_ARQM68K_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQM68K_POST_EXTRACT_HOOKS += LIBRETRO_ARQM68K_EXTRACT_ARQULATORS

LIBRETRO_ARQM68K_BUILD_OPTS = --target arq_m68k_libretro

define LIBRETRO_ARQM68K_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQM68K_BUILDDIR)/arq_m68k_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_m68k_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_m68k_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_m68k_libretro.info
	$(INSTALL) -D -m 0644 $(LIBRETRO_PUAE_DIR)/retrodep/whdload/WHDLoad_files/C/WHDLoad \
		$(TARGET_DIR)/usr/share/nuubos/emulation/system/WHDLoad
endef

$(eval $(cmake-package))
