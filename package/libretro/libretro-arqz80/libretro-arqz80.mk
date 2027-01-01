################################################################################
#
# libretro-arqz80
#
################################################################################

# arqZ80: ZX Spectrum, Amstrad CPC, SAM Coupe, Sharp X1 and PC-88
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
# It has no ROMs inside: the ZX Spectrum's and CPC's come from Fuse and
# Caprice32 (roms.py) and emud copies them to the BIOS folder.
LIBRETRO_ARQZ80_VERSION = 82fd0e4272b216c225de446b3464b92ce18818fa
LIBRETRO_ARQZ80_SITE = $(call github,Arqulation,arqZ80,$(LIBRETRO_ARQZ80_VERSION))
LIBRETRO_ARQZ80_LICENSE = GPL-2.0
LIBRETRO_ARQZ80_LICENSE_FILES = LICENSE
LIBRETRO_ARQZ80_DEPENDENCIES = zlib libretro-core-info libretro-fuse libretro-cap32 host-python3
LIBRETRO_ARQZ80_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQZ80_ARQULATORS = 1537d337806db1e96a571419f625276b9ae585c0
LIBRETRO_ARQZ80_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQZ80_ARQULATORS).tar.gz

define LIBRETRO_ARQZ80_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQZ80_DL_DIR)/$(LIBRETRO_ARQZ80_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQZ80_POST_EXTRACT_HOOKS += LIBRETRO_ARQZ80_EXTRACT_ARQULATORS

LIBRETRO_ARQZ80_BUILD_OPTS = --target arq_z80_libretro

define LIBRETRO_ARQZ80_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQZ80_BUILDDIR)/arq_z80_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_z80_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_z80_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_z80_libretro.info
	$(HOST_DIR)/bin/python3 $(LIBRETRO_ARQZ80_PKGDIR)/roms.py \
		$(TARGET_DIR)/usr/share/nuubos/emulation/system $(LIBRETRO_FUSE_DIR) $(LIBRETRO_CAP32_DIR)
endef

$(eval $(cmake-package))
