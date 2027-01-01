################################################################################
#
# libretro-arqneo
#
################################################################################

# arqNEO: Neo Geo and Neo Geo CD
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQNEO_VERSION = a44b672cfacfd0baa81a4171d4bfdfd5baffe0c6
LIBRETRO_ARQNEO_SITE = $(call github,Arqulation,arqNEO,$(LIBRETRO_ARQNEO_VERSION))
LIBRETRO_ARQNEO_LICENSE = GPL-2.0, BSD-3-Clause-Geolith, BSD-3-Clause-MAME, BSD-3-Clause-ymfm
LIBRETRO_ARQNEO_LICENSE_FILES = LICENSE LICENSES/BSD-3-Clause-Geolith.txt LICENSES/BSD-3-Clause-MAME.txt LICENSES/BSD-3-Clause-ymfm.txt
LIBRETRO_ARQNEO_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQNEO_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQNEO_ARQULATORS = 140c3fd5f436ad69dac610edf258242c87191f1d
LIBRETRO_ARQNEO_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQNEO_ARQULATORS).tar.gz

define LIBRETRO_ARQNEO_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQNEO_DL_DIR)/$(LIBRETRO_ARQNEO_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQNEO_POST_EXTRACT_HOOKS += LIBRETRO_ARQNEO_EXTRACT_ARQULATORS

LIBRETRO_ARQNEO_BUILD_OPTS = --target arq_neo_libretro

define LIBRETRO_ARQNEO_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQNEO_BUILDDIR)/arq_neo_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_neo_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_neo_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_neo_libretro.info
endef

$(eval $(cmake-package))
