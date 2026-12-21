################################################################################
#
# nuubos-displayd
#
################################################################################

NUUBOS_DISPLAYD_VERSION = 1.0
NUUBOS_DISPLAYD_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-displayd/src
NUUBOS_DISPLAYD_SITE_METHOD = local
NUUBOS_DISPLAYD_LICENSE = GPL-3.0+, HPND-sell-variant (wlr-gamma-control protocol)
NUUBOS_DISPLAYD_LICENSE_FILES = LICENSE protocols/wlr-gamma-control-unstable-v1.xml
NUUBOS_DISPLAYD_DEPENDENCIES = libdrm wayland host-wayland

define NUUBOS_DISPLAYD_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror \
		-I$(STAGING_DIR)/usr/include/libdrm \
		$(@D)/displayd.c $(@D)/kms.c \
		-o $(@D)/nuubos-displayd -ldrm
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror \
		$(@D)/displayctl.c \
		-o $(@D)/nuubos-displayctl
	$(HOST_DIR)/bin/wayland-scanner client-header \
		$(@D)/protocols/wlr-gamma-control-unstable-v1.xml \
		$(@D)/wlr-gamma-control-unstable-v1-client-protocol.h
	$(HOST_DIR)/bin/wayland-scanner private-code \
		$(@D)/protocols/wlr-gamma-control-unstable-v1.xml \
		$(@D)/wlr-gamma-control-unstable-v1-protocol.c
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -I$(@D) \
		$(@D)/nightlight.c $(@D)/wlr-gamma-control-unstable-v1-protocol.c \
		-o $(@D)/nuubos-nightlight -lwayland-client -lm
endef

define NUUBOS_DISPLAYD_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/nuubos-displayd \
		$(TARGET_DIR)/usr/sbin/nuubos-displayd
	$(INSTALL) -D -m 0755 $(@D)/nuubos-displayctl \
		$(TARGET_DIR)/usr/bin/nuubos-displayctl
	$(INSTALL) -D -m 0755 $(@D)/nuubos-nightlight \
		$(TARGET_DIR)/usr/bin/nuubos-nightlight
	$(INSTALL) -D -m 0755 $(@D)/S07nuubos-display-brightness \
		$(TARGET_DIR)/etc/init.d/S07nuubos-display-brightness
	$(INSTALL) -D -m 0755 $(@D)/S08nuubos-displayd \
		$(TARGET_DIR)/etc/init.d/S08nuubos-displayd
	$(INSTALL) -D -m 0755 $(@D)/post-wake-backlight \
		$(TARGET_DIR)/usr/lib/nuubos/lifecycle-hooks/post-wake.d/10-backlight
endef

$(eval $(generic-package))
