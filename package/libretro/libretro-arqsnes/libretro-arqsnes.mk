################################################################################
#
# libretro-arqsnes
#
################################################################################

# arqSNES: Super Nintendo, Satellaview and Sufami Turbo
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQSNES_VERSION = 3f35b32c3064149a78981e5ed01ee575d6ba5d83
LIBRETRO_ARQSNES_SITE = $(call github,Arqulation,arqSNES,$(LIBRETRO_ARQSNES_VERSION))
LIBRETRO_ARQSNES_LICENSE = GPL-2.0, ISC-ares, MPL-2.0, SameBoy
LIBRETRO_ARQSNES_LICENSE_FILES = LICENSE LICENSES/ISC-ares.txt LICENSES/MPL-2.0.txt LICENSES/SameBoy.txt
LIBRETRO_ARQSNES_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQSNES_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQSNES_ARQULATORS = 6d695d384160a23ff572cd006de2e14a81b26b79
LIBRETRO_ARQSNES_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQSNES_ARQULATORS).tar.gz

define LIBRETRO_ARQSNES_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQSNES_DL_DIR)/$(LIBRETRO_ARQSNES_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQSNES_POST_EXTRACT_HOOKS += LIBRETRO_ARQSNES_EXTRACT_ARQULATORS

LIBRETRO_ARQSNES_BUILD_OPTS = --target arq_snes_libretro

define LIBRETRO_ARQSNES_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQSNES_BUILDDIR)/arq_snes_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_snes_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_snes_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_snes_libretro.info
endef

$(eval $(cmake-package))
