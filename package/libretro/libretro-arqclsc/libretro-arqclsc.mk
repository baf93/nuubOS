################################################################################
#
# libretro-arqclsc
#
################################################################################

# arqCLSC: Intellivision, Odyssey2, Channel F, Vectrex, Cassette Vision
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
# The Vectrex's executive ROM comes from vecx (exec-rom.py); emud copies it to
# the BIOS folder.
LIBRETRO_ARQCLSC_VERSION = ec7d1cb4a33bca6552cef25fb19f941bc0db40ba
LIBRETRO_ARQCLSC_SITE = $(call github,Arqulation,arqCLSC,$(LIBRETRO_ARQCLSC_VERSION))
LIBRETRO_ARQCLSC_LICENSE = GPL-2.0, CC0-1.0
LIBRETRO_ARQCLSC_LICENSE_FILES = LICENSE LICENSES/CC0-1.0.txt LICENSES/components.txt
LIBRETRO_ARQCLSC_DEPENDENCIES = zlib libretro-core-info libretro-vecx host-python3
LIBRETRO_ARQCLSC_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQCLSC_ARQULATORS = 6d695d384160a23ff572cd006de2e14a81b26b79
LIBRETRO_ARQCLSC_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQCLSC_ARQULATORS).tar.gz

define LIBRETRO_ARQCLSC_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQCLSC_DL_DIR)/$(LIBRETRO_ARQCLSC_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQCLSC_POST_EXTRACT_HOOKS += LIBRETRO_ARQCLSC_EXTRACT_ARQULATORS

LIBRETRO_ARQCLSC_BUILD_OPTS = --target arq_clsc_libretro

define LIBRETRO_ARQCLSC_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQCLSC_BUILDDIR)/arq_clsc_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_clsc_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_clsc_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_clsc_libretro.info
	$(INSTALL) -d $(TARGET_DIR)/usr/share/nuubos/emulation/system
	$(HOST_DIR)/bin/python3 $(LIBRETRO_ARQCLSC_PKGDIR)/exec-rom.py $(LIBRETRO_VECX_DIR)/bios/system.h \
		$(TARGET_DIR)/usr/share/nuubos/emulation/system/exec_rom.bin
endef

$(eval $(cmake-package))
