################################################################################
#
# libretro-arqgen
#
################################################################################

# arqGEN: SG-1000, Master System, Game Gear, Mega Drive, Mega CD, 32X and ColecoVision
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQGEN_VERSION = baf142cc779f04117ebab3c6f011cf61469de9c4
LIBRETRO_ARQGEN_SITE = $(call github,Arqulation,arqGEN,$(LIBRETRO_ARQGEN_VERSION))
LIBRETRO_ARQGEN_LICENSE = GPL-2.0, BSD-3-Clause-MAME, BSD-3-Clause-libchdr, ISC-ares, MIT-0-or-PublicDomain-dr_mp3, MIT-emu2413, MIT-or-PublicDomain-stb_vorbis
LIBRETRO_ARQGEN_LICENSE_FILES = LICENSE LICENSES/BSD-3-Clause-MAME.txt LICENSES/BSD-3-Clause-libchdr.txt LICENSES/ISC-ares.txt LICENSES/MIT-0-or-PublicDomain-dr_mp3.txt LICENSES/MIT-emu2413.txt LICENSES/MIT-or-PublicDomain-stb_vorbis.txt
LIBRETRO_ARQGEN_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQGEN_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQGEN_ARQULATORS = 35f32b23e4f87a937cf5c73b445849096279997d
LIBRETRO_ARQGEN_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQGEN_ARQULATORS).tar.gz

define LIBRETRO_ARQGEN_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQGEN_DL_DIR)/$(LIBRETRO_ARQGEN_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQGEN_POST_EXTRACT_HOOKS += LIBRETRO_ARQGEN_EXTRACT_ARQULATORS

LIBRETRO_ARQGEN_BUILD_OPTS = --target arq_gen_libretro

define LIBRETRO_ARQGEN_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQGEN_BUILDDIR)/arq_gen_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_gen_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_gen_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_gen_libretro.info
endef

$(eval $(cmake-package))
