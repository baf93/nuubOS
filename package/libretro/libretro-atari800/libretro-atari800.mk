################################################################################
#
# libretro-atari800
#
################################################################################

# Atari800 (Atari 400/800/XL/XE/5200). Pinned upstream commit; part of the
# default H700 core matrix (package/libretro/README.md).
LIBRETRO_ATARI800_VERSION = 87ed799f7c7f4366f4253169a1cddc7efb9ab80d
LIBRETRO_ATARI800_SITE = $(call github,libretro,libretro-atari800,$(LIBRETRO_ATARI800_VERSION))
LIBRETRO_ATARI800_LICENSE = GPL-2.0
LIBRETRO_ATARI800_LICENSE_FILES = atari800/COPYING

define LIBRETRO_ATARI800_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LIBRETRO_CORE_ENV) $(MAKE) -C $(@D) -f Makefile \
		$(LIBRETRO_CORE_MAKE_OPTS) LD="$(TARGET_CC)"
endef

define LIBRETRO_ATARI800_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/atari800_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/atari800_libretro.so
endef

$(eval $(generic-package))
