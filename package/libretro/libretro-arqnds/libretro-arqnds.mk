################################################################################
#
# libretro-arqnds
#
################################################################################

# arqNDS: Nintendo DS
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQNDS_VERSION = e1d4d401b14625e965f6d4c149b23e9593513a72
LIBRETRO_ARQNDS_SITE = $(call github,Arqulation,arqNDS,$(LIBRETRO_ARQNDS_VERSION))
LIBRETRO_ARQNDS_LICENSE = GPL-2.0
LIBRETRO_ARQNDS_LICENSE_FILES = LICENSE
LIBRETRO_ARQNDS_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQNDS_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQNDS_ARQULATORS = 140c3fd5f436ad69dac610edf258242c87191f1d
LIBRETRO_ARQNDS_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQNDS_ARQULATORS).tar.gz

define LIBRETRO_ARQNDS_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQNDS_DL_DIR)/$(LIBRETRO_ARQNDS_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQNDS_POST_EXTRACT_HOOKS += LIBRETRO_ARQNDS_EXTRACT_ARQULATORS

LIBRETRO_ARQNDS_BUILD_OPTS = --target arq_nds_libretro

define LIBRETRO_ARQNDS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQNDS_BUILDDIR)/arq_nds_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_nds_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_nds_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_nds_libretro.info
endef

$(eval $(cmake-package))
