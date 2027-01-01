################################################################################
#
# libretro-arqmos
#
################################################################################

# arqMOS: Supervision, Gamate, Apple II
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQMOS_VERSION = e2cf706fc8164ee24bf6d65a23e81094a03faece
LIBRETRO_ARQMOS_SITE = $(call github,Arqulation,arqMOS,$(LIBRETRO_ARQMOS_VERSION))
LIBRETRO_ARQMOS_LICENSE = GPL-2.0
LIBRETRO_ARQMOS_LICENSE_FILES = LICENSE
LIBRETRO_ARQMOS_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQMOS_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQMOS_ARQULATORS = c87f5fda3dbcc3280de0d8fbd294cb922e5b3d0a
LIBRETRO_ARQMOS_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQMOS_ARQULATORS).tar.gz

define LIBRETRO_ARQMOS_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQMOS_DL_DIR)/$(LIBRETRO_ARQMOS_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQMOS_POST_EXTRACT_HOOKS += LIBRETRO_ARQMOS_EXTRACT_ARQULATORS

LIBRETRO_ARQMOS_BUILD_OPTS = --target arq_mos_libretro

define LIBRETRO_ARQMOS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQMOS_BUILDDIR)/arq_mos_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_mos_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_mos_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_mos_libretro.info
endef

$(eval $(cmake-package))
