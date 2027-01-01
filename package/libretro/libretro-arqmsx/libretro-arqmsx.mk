################################################################################
#
# libretro-arqmsx
#
################################################################################

# arqMSX: MSX, MSX2, MSX2+ and turbo R
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQMSX_VERSION = 282e57e5945c70c5706c7a18adad70c363ab0e88
LIBRETRO_ARQMSX_SITE = $(call github,Arqulation,arqMSX,$(LIBRETRO_ARQMSX_VERSION))
LIBRETRO_ARQMSX_LICENSE = GPL-2.0
LIBRETRO_ARQMSX_LICENSE_FILES = LICENSE
LIBRETRO_ARQMSX_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQMSX_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQMSX_ARQULATORS = 5df69be4bee7ee40659e1bff45c7472c6c650cae
LIBRETRO_ARQMSX_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQMSX_ARQULATORS).tar.gz

define LIBRETRO_ARQMSX_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQMSX_DL_DIR)/$(LIBRETRO_ARQMSX_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQMSX_POST_EXTRACT_HOOKS += LIBRETRO_ARQMSX_EXTRACT_ARQULATORS

LIBRETRO_ARQMSX_BUILD_OPTS = --target arq_msx_libretro

define LIBRETRO_ARQMSX_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQMSX_BUILDDIR)/arq_msx_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_msx_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_msx_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_msx_libretro.info
endef

$(eval $(cmake-package))
