################################################################################
#
# libretro-nestopia
#
################################################################################

# Nestopia UE (NES / Famicom / FDS), a second NES core next to FCEUmm
# (nightly 3, Discord request: its accuracy and palette). Pinned upstream
# commit; cores.conf keeps FCEUmm first, Nestopia is a per-game or
# per-system Core choice (package/libretro/README.md).
LIBRETRO_NESTOPIA_VERSION = d071ee07c39b5501bb7de5122beae05e11649fc6
LIBRETRO_NESTOPIA_SITE = $(call github,libretro,nestopia,$(LIBRETRO_NESTOPIA_VERSION))
LIBRETRO_NESTOPIA_LICENSE = GPL-2.0+
LIBRETRO_NESTOPIA_LICENSE_FILES = COPYING

define LIBRETRO_NESTOPIA_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LIBRETRO_CORE_ENV) $(MAKE) -C $(@D)/libretro \
		$(LIBRETRO_CORE_MAKE_OPTS) LD="$(TARGET_CXX)"
endef

define LIBRETRO_NESTOPIA_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libretro/nestopia_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/nestopia_libretro.so
endef

$(eval $(generic-package))
