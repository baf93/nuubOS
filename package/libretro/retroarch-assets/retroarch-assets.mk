################################################################################
#
# retroarch-assets
#
################################################################################

RETROARCH_ASSETS_VERSION = 8c918e2872482139273374ef4cc6c7aff34d7585
RETROARCH_ASSETS_SITE = $(call github,libretro,retroarch-assets,$(RETROARCH_ASSETS_VERSION))
RETROARCH_ASSETS_LICENSE = CC-BY-4.0
RETROARCH_ASSETS_LICENSE_FILES = COPYING

# Ozone (the default RetroArch Advanced menu) only: its icons and fonts,
# the XMB monochrome icons it uses for content/systems and the western
# fallback + OSD fonts. CJK/Thai/Ethiopic fonts, wallpapers, sounds and the
# other menu themes are not installed (about 15 MB instead of ~600 MB).
RETROARCH_ASSETS_DIRS = ozone xmb/monochrome/png
# Without a GPU the menu is rgui (nuubos-emud): its Asian and Cyrillic letters.
ifeq ($(BR2_PACKAGE_MESA3D),)
RETROARCH_ASSETS_DIRS += rgui/font
endif
RETROARCH_ASSETS_FILES = pkg/fallback-font.ttf pkg/osd-font.ttf

define RETROARCH_ASSETS_INSTALL_TARGET_CMDS
	rm -rf $(TARGET_DIR)/usr/share/retroarch/assets
	$(foreach d,$(RETROARCH_ASSETS_DIRS),\
		mkdir -p $(TARGET_DIR)/usr/share/retroarch/assets/$(d) && \
		cp -a $(@D)/$(d)/. $(TARGET_DIR)/usr/share/retroarch/assets/$(d)/$(sep))
	$(foreach f,$(RETROARCH_ASSETS_FILES),\
		$(INSTALL) -D -m 0644 $(@D)/$(f) \
			$(TARGET_DIR)/usr/share/retroarch/assets/$(f)$(sep))
	$(INSTALL) -D -m 0644 $(@D)/COPYING \
		$(TARGET_DIR)/usr/share/retroarch/assets/COPYING
endef

$(eval $(generic-package))
