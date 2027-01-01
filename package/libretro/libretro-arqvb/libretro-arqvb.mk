################################################################################
#
# libretro-arqvb
#
################################################################################

# arqVB: Virtual Boy
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQVB_VERSION = cf5a8db7a0ea7b69cd7b65582adb79cb610cac3a
LIBRETRO_ARQVB_SITE = $(call github,Arqulation,arqVB,$(LIBRETRO_ARQVB_VERSION))
LIBRETRO_ARQVB_LICENSE = GPL-2.0
LIBRETRO_ARQVB_LICENSE_FILES = LICENSE
LIBRETRO_ARQVB_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQVB_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQVB_ARQULATORS = b427574d719de7e4946b762e350b2c47bb03d916
LIBRETRO_ARQVB_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQVB_ARQULATORS).tar.gz

define LIBRETRO_ARQVB_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQVB_DL_DIR)/$(LIBRETRO_ARQVB_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQVB_POST_EXTRACT_HOOKS += LIBRETRO_ARQVB_EXTRACT_ARQULATORS

LIBRETRO_ARQVB_BUILD_OPTS = --target arq_vb_libretro

define LIBRETRO_ARQVB_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQVB_BUILDDIR)/arq_vb_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_vb_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_vb_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_vb_libretro.info
endef

$(eval $(cmake-package))
