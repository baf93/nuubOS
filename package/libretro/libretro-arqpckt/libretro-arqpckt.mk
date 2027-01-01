################################################################################
#
# libretro-arqpckt
#
################################################################################

# arqPCKT: WonderSwan, Neo Geo Pocket, Pokemon Mini and Game.com
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQPCKT_VERSION = 23e8398fd60e8ae27e9a84d89301ece3b3c3e4ff
LIBRETRO_ARQPCKT_SITE = $(call github,Arqulation,arqPCKT,$(LIBRETRO_ARQPCKT_VERSION))
LIBRETRO_ARQPCKT_LICENSE = GPL-2.0, ISC-ares
LIBRETRO_ARQPCKT_LICENSE_FILES = LICENSE LICENSES/ISC-ares.txt
LIBRETRO_ARQPCKT_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQPCKT_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQPCKT_ARQULATORS = 140c3fd5f436ad69dac610edf258242c87191f1d
LIBRETRO_ARQPCKT_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQPCKT_ARQULATORS).tar.gz

define LIBRETRO_ARQPCKT_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQPCKT_DL_DIR)/$(LIBRETRO_ARQPCKT_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQPCKT_POST_EXTRACT_HOOKS += LIBRETRO_ARQPCKT_EXTRACT_ARQULATORS

LIBRETRO_ARQPCKT_BUILD_OPTS = --target arq_pckt_libretro

define LIBRETRO_ARQPCKT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQPCKT_BUILDDIR)/arq_pckt_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_pckt_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_pckt_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_pckt_libretro.info
endef

$(eval $(cmake-package))
