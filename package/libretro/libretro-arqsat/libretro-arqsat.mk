################################################################################
#
# libretro-arqsat
#
################################################################################

# arqSAT: Saturn
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQSAT_VERSION = 5298ddb71b303ab683b175382237315eb581f43a
LIBRETRO_ARQSAT_SITE = $(call github,Arqulation,arqSAT,$(LIBRETRO_ARQSAT_VERSION))
LIBRETRO_ARQSAT_LICENSE = GPL-2.0
LIBRETRO_ARQSAT_LICENSE_FILES = LICENSE
LIBRETRO_ARQSAT_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQSAT_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQSAT_ARQULATORS = ba972e80fb2c55695ce1300a42133c5a2095f725
LIBRETRO_ARQSAT_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQSAT_ARQULATORS).tar.gz

define LIBRETRO_ARQSAT_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQSAT_DL_DIR)/$(LIBRETRO_ARQSAT_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQSAT_POST_EXTRACT_HOOKS += LIBRETRO_ARQSAT_EXTRACT_ARQULATORS

LIBRETRO_ARQSAT_BUILD_OPTS = --target arq_sat_libretro

define LIBRETRO_ARQSAT_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQSAT_BUILDDIR)/arq_sat_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_sat_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_sat_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_sat_libretro.info
endef

$(eval $(cmake-package))
