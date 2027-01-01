################################################################################
#
# libretro-arqcade
#
################################################################################

# arqCADE: 2D arcade boards (CPS1-3, Neo Geo and many more)
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQCADE_VERSION = d1c926ca23cfb1572b611d22de02b5db0e4e011d
LIBRETRO_ARQCADE_SITE = $(call github,Arqulation,arqCADE,$(LIBRETRO_ARQCADE_VERSION))
LIBRETRO_ARQCADE_LICENSE = GPL-2.0, BSD-3-Clause-MAME, CC-BY-4.0-cps2-reverse, CC0-1.0-MAME, GPL-2.0-or-later-MAME, ISC-ares, LGPL-2.1-or-later-MAME, BSD-3-Clause-Geolith, BSD-3-Clause-ymfm
LIBRETRO_ARQCADE_LICENSE_FILES = LICENSE LICENSES/BSD-3-Clause-MAME.txt LICENSES/CC-BY-4.0-cps2-reverse.txt LICENSES/CC0-1.0-MAME.txt LICENSES/GPL-2.0-or-later-MAME.txt LICENSES/ISC-ares.txt LICENSES/LGPL-2.1-or-later-MAME.txt arqneo/LICENSES/BSD-3-Clause-Geolith.txt arqneo/LICENSES/BSD-3-Clause-ymfm.txt
LIBRETRO_ARQCADE_DEPENDENCIES = zlib libretro-core-info host-python3
LIBRETRO_ARQCADE_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQCADE_ARQULATORS = ba972e80fb2c55695ce1300a42133c5a2095f725
# Its Neo Geo boards are arqNEO's, another submodule.
LIBRETRO_ARQCADE_ARQNEO = 21a82506069cb0a874c269a77ed572609d6de171
LIBRETRO_ARQCADE_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQCADE_ARQULATORS).tar.gz \
	https://github.com/Arqulation/arqNEO/archive/$(LIBRETRO_ARQCADE_ARQNEO).tar.gz

define LIBRETRO_ARQCADE_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQCADE_DL_DIR)/$(LIBRETRO_ARQCADE_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
	mkdir -p $(@D)/arqneo
	gzip -dc $(LIBRETRO_ARQCADE_DL_DIR)/$(LIBRETRO_ARQCADE_ARQNEO).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqneo $(TAR_OPTIONS) -
endef
LIBRETRO_ARQCADE_POST_EXTRACT_HOOKS += LIBRETRO_ARQCADE_EXTRACT_ARQULATORS

LIBRETRO_ARQCADE_BUILD_OPTS = --target arq_cade_libretro

define LIBRETRO_ARQCADE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQCADE_BUILDDIR)/arq_cade_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_cade_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_cade_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_cade_libretro.info
endef

$(eval $(cmake-package))
