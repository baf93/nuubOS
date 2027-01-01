################################################################################
#
# libretro-arqdc
#
################################################################################

# arqDC: Dreamcast, NAOMI and Atomiswave
# (1.1, maintainer decision 2027-01-01): an extra choice in Game/System
# Settings, never the default. Its shared parts are the arqulators git
# submodule, fetched at the commit this version names.
LIBRETRO_ARQDC_VERSION = 1bbe150b16e523da302a58bcf8f40f91438b4632
LIBRETRO_ARQDC_SITE = $(call github,Arqulation,arqDC,$(LIBRETRO_ARQDC_VERSION))
LIBRETRO_ARQDC_LICENSE = GPL-2.0
LIBRETRO_ARQDC_LICENSE_FILES = LICENSE
LIBRETRO_ARQDC_DEPENDENCIES = zlib libretro-core-info
LIBRETRO_ARQDC_SUPPORTS_IN_SOURCE_BUILD = NO
LIBRETRO_ARQDC_ARQULATORS = ba972e80fb2c55695ce1300a42133c5a2095f725
LIBRETRO_ARQDC_EXTRA_DOWNLOADS = https://github.com/Arqulation/Arqulators/archive/$(LIBRETRO_ARQDC_ARQULATORS).tar.gz

define LIBRETRO_ARQDC_EXTRACT_ARQULATORS
	mkdir -p $(@D)/arqulators
	gzip -dc $(LIBRETRO_ARQDC_DL_DIR)/$(LIBRETRO_ARQDC_ARQULATORS).tar.gz | \
		$(TAR) --strip-components=1 -C $(@D)/arqulators $(TAR_OPTIONS) -
endef
LIBRETRO_ARQDC_POST_EXTRACT_HOOKS += LIBRETRO_ARQDC_EXTRACT_ARQULATORS

LIBRETRO_ARQDC_BUILD_OPTS = --target arq_dc_libretro

define LIBRETRO_ARQDC_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(LIBRETRO_ARQDC_BUILDDIR)/arq_dc_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/arq_dc_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/libretro/arq_dc_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/arq_dc_libretro.info
endef

$(eval $(cmake-package))
