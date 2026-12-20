################################################################################
#
# nuubos-zerotier
#
################################################################################

NUUBOS_ZEROTIER_VERSION = 0.1.0
NUUBOS_ZEROTIER_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-zerotier/src
NUUBOS_ZEROTIER_SITE_METHOD = local
NUUBOS_ZEROTIER_LICENSE = GPL-3.0+
NUUBOS_ZEROTIER_LICENSE_FILES = LICENSE
NUUBOS_ZEROTIER_DEPENDENCIES = cjson libcurl zerotier-one

define NUUBOS_ZEROTIER_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		$(@D)/ztd.c -o $(@D)/nuubos-ztd -lcjson -lcurl
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror \
		$(@D)/ztctl.c -o $(@D)/nuubos-ztctl
endef

define NUUBOS_ZEROTIER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/nuubos-ztd $(TARGET_DIR)/usr/sbin/nuubos-ztd
	$(INSTALL) -D -m 0755 $(@D)/nuubos-ztctl $(TARGET_DIR)/usr/bin/nuubos-ztctl
	$(INSTALL) -D -m 0755 $(@D)/S49nuubos-ztd $(TARGET_DIR)/etc/init.d/S49nuubos-ztd
endef

$(eval $(generic-package))
