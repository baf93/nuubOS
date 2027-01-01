################################################################################
#
# libretro-arqcmdr
#
################################################################################

# arqCMDR: Commodore 64
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQCMDR_VERSION = 8381ef51f20edb89c1a5f9d7148fe934c1a73824
LIBRETRO_ARQCMDR_SITE = $(call github,Arqulation,arqCMDR,$(LIBRETRO_ARQCMDR_VERSION))
LIBRETRO_ARQCMDR_LICENSE = GPL-2.0
LIBRETRO_ARQCMDR_LICENSE_FILES = LICENSE
LIBRETRO_ARQCMDR_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQCMDR_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQCMDR_ARQULATORS = 541e9ffc46ced4e8d048cb6df7f795f294bc4761
LIBRETRO_ARQCMDR_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQCMDR_ARQULATORS).tar.gz

define LIBRETRO_ARQCMDR_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQCMDR_DL_DIR)/$(LIBRETRO_ARQCMDR_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQCMDR_POST_EXTRACT_HOOKS += LIBRETRO_ARQCMDR_EXTRACT_ARQULATORS

LIBRETRO_ARQCMDR_BUILD_OPTS = --target arq_cmdr_libretro

define LIBRETRO_ARQCMDR_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQCMDR_BUILDDIR)/arq_cmdr_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_cmdr_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_cmdr_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_cmdr_libretro.info
endef

$(eval $(cmake-package))
