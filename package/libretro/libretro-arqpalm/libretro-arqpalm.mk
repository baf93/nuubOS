################################################################################
#
# libretro-arqpalm
#
################################################################################

# arqPALM: Palm OS
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQPALM_VERSION = d6ad0ede4916ed39ef2b9a21a619a785b4cc09f6
LIBRETRO_ARQPALM_SITE = $(call github,Arqulation,arqPALM,$(LIBRETRO_ARQPALM_VERSION))
LIBRETRO_ARQPALM_LICENSE = GPL-2.0
LIBRETRO_ARQPALM_LICENSE_FILES = LICENSE
LIBRETRO_ARQPALM_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQPALM_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQPALM_ARQULATORS = 88197bc712c543b1bf4eeea63641c69acd5072be
LIBRETRO_ARQPALM_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQPALM_ARQULATORS).tar.gz

define LIBRETRO_ARQPALM_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQPALM_DL_DIR)/$(LIBRETRO_ARQPALM_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQPALM_POST_EXTRACT_HOOKS += LIBRETRO_ARQPALM_EXTRACT_ARQULATORS

LIBRETRO_ARQPALM_BUILD_OPTS = --target arq_palm_libretro

define LIBRETRO_ARQPALM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQPALM_BUILDDIR)/arq_palm_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_palm_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_palm_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_palm_libretro.info
endef

$(eval $(cmake-package))
