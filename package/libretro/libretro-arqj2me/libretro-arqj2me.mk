################################################################################
#
# libretro-arqj2me
#
################################################################################

# arqJ2ME: Java ME phone games
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQJ2ME_VERSION = 3c457dab4e4471d1f64765b41d3df524608078d3
LIBRETRO_ARQJ2ME_SITE = $(call github,Arqulation,arqJ2ME,$(LIBRETRO_ARQJ2ME_VERSION))
LIBRETRO_ARQJ2ME_LICENSE = GPL-3.0, Apache-2.0-opencore-amr, GPL-2.0+ (FAAD2), MIT (miniz, dr_mp3)
LIBRETRO_ARQJ2ME_LICENSE_FILES = LICENSE LICENSES/Apache-2.0-opencore-amr.txt LICENSES/GPL-2.0.txt LICENSES/THIRD-PARTY.txt
LIBRETRO_ARQJ2ME_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQJ2ME_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQJ2ME_ARQULATORS = ec90e8a7358faa8971f1ce4a6d998009b52a7f8e
LIBRETRO_ARQJ2ME_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQJ2ME_ARQULATORS).tar.gz

define LIBRETRO_ARQJ2ME_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQJ2ME_DL_DIR)/$(LIBRETRO_ARQJ2ME_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQJ2ME_POST_EXTRACT_HOOKS += LIBRETRO_ARQJ2ME_EXTRACT_ARQULATORS

LIBRETRO_ARQJ2ME_BUILD_OPTS = --target arq_j2me_libretro

define LIBRETRO_ARQJ2ME_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQJ2ME_BUILDDIR)/arq_j2me_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_j2me_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_j2me_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_j2me_libretro.info
endef

$(eval $(cmake-package))
