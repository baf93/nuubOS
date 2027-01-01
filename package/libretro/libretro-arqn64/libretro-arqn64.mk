################################################################################
#
# libretro-arqn64
#
################################################################################

# arqN64: Nintendo 64
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQN64_VERSION = 07c1d4b80992c3547f6525f9012edf3fe8e7860f
LIBRETRO_ARQN64_SITE = $(call github,Arqulation,arqN64,$(LIBRETRO_ARQN64_VERSION))
LIBRETRO_ARQN64_LICENSE = GPL-2.0, paraLLEl-RDP
LIBRETRO_ARQN64_LICENSE_FILES = LICENSE LICENSES/paraLLEl-RDP.txt
LIBRETRO_ARQN64_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQN64_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQN64_ARQULATORS = 140c3fd5f436ad69dac610edf258242c87191f1d
LIBRETRO_ARQN64_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQN64_ARQULATORS).tar.gz

define LIBRETRO_ARQN64_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQN64_DL_DIR)/$(LIBRETRO_ARQN64_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQN64_POST_EXTRACT_HOOKS += LIBRETRO_ARQN64_EXTRACT_ARQULATORS

LIBRETRO_ARQN64_BUILD_OPTS = --target arq_n64_libretro

define LIBRETRO_ARQN64_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQN64_BUILDDIR)/arq_n64_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_n64_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_n64_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_n64_libretro.info
endef

$(eval $(cmake-package))
