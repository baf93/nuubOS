################################################################################
#
# libretro-arqpsx
#
################################################################################

# arqPSX: PlayStation
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQPSX_VERSION = 9124ed9a463c92483ffb66dc7a137866688176ef
LIBRETRO_ARQPSX_SITE = $(call github,Arqulation,arqPSX,$(LIBRETRO_ARQPSX_VERSION))
LIBRETRO_ARQPSX_LICENSE = GPL-2.0
LIBRETRO_ARQPSX_LICENSE_FILES = LICENSE
LIBRETRO_ARQPSX_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQPSX_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQPSX_ARQULATORS = 140c3fd5f436ad69dac610edf258242c87191f1d
LIBRETRO_ARQPSX_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQPSX_ARQULATORS).tar.gz

define LIBRETRO_ARQPSX_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQPSX_DL_DIR)/$(LIBRETRO_ARQPSX_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQPSX_POST_EXTRACT_HOOKS += LIBRETRO_ARQPSX_EXTRACT_ARQULATORS

LIBRETRO_ARQPSX_BUILD_OPTS = --target arq_psx_libretro

define LIBRETRO_ARQPSX_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQPSX_BUILDDIR)/arq_psx_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_psx_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_psx_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_psx_libretro.info
endef

$(eval $(cmake-package))
