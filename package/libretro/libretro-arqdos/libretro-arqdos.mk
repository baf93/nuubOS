################################################################################
#
# libretro-arqdos
#
################################################################################

# arqDOS: DOS PCs and PC-98
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQDOS_VERSION = dabe52c2c004680176e3eca13398681acf08b72d
LIBRETRO_ARQDOS_SITE = $(call github,Arqulation,arqDOS,$(LIBRETRO_ARQDOS_VERSION))
LIBRETRO_ARQDOS_LICENSE = GPL-2.0
LIBRETRO_ARQDOS_LICENSE_FILES = LICENSE
LIBRETRO_ARQDOS_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQDOS_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQDOS_ARQULATORS = be694c951af8ed1e5f24c7dce21efa882061303a
LIBRETRO_ARQDOS_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQDOS_ARQULATORS).tar.gz

define LIBRETRO_ARQDOS_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQDOS_DL_DIR)/$(LIBRETRO_ARQDOS_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQDOS_POST_EXTRACT_HOOKS += LIBRETRO_ARQDOS_EXTRACT_ARQULATORS

LIBRETRO_ARQDOS_BUILD_OPTS = --target arq_dos_libretro

define LIBRETRO_ARQDOS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQDOS_BUILDDIR)/arq_dos_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_dos_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_dos_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_dos_libretro.info
endef

$(eval $(cmake-package))
