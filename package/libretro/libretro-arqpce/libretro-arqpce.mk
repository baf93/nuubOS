################################################################################
#
# libretro-arqpce
#
################################################################################

# arqPCE: PC Engine, SuperGrafx and PC Engine CD
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQPCE_VERSION = 7b35d7474f87594b1ef90c30bcb4740992ee686b
LIBRETRO_ARQPCE_SITE = $(call github,Arqulation,arqPCE,$(LIBRETRO_ARQPCE_VERSION))
LIBRETRO_ARQPCE_LICENSE = GPL-2.0
LIBRETRO_ARQPCE_LICENSE_FILES = LICENSE
LIBRETRO_ARQPCE_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQPCE_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQPCE_ARQULATORS = 55bd0b01746aeac093f4c80dce1b86869d081940
LIBRETRO_ARQPCE_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQPCE_ARQULATORS).tar.gz

define LIBRETRO_ARQPCE_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQPCE_DL_DIR)/$(LIBRETRO_ARQPCE_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQPCE_POST_EXTRACT_HOOKS += LIBRETRO_ARQPCE_EXTRACT_ARQULATORS

LIBRETRO_ARQPCE_BUILD_OPTS = --target arq_pce_libretro

define LIBRETRO_ARQPCE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQPCE_BUILDDIR)/arq_pce_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_pce_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_pce_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_pce_libretro.info
endef

$(eval $(cmake-package))
