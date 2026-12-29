################################################################################
#
# nuubos-kexec
#
################################################################################

NUUBOS_KEXEC_VERSION = 0.1
NUUBOS_KEXEC_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-kexec/src
NUUBOS_KEXEC_SITE_METHOD = local
NUUBOS_KEXEC_LICENSE = GPL-3.0+
NUUBOS_KEXEC_LICENSE_FILES = LICENSE

define NUUBOS_KEXEC_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -std=gnu11 -Wall -Wextra -Werror \
		$(@D)/nuubos-kexec.c -o $(@D)/nuubos-kexec
endef

define NUUBOS_KEXEC_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/nuubos-kexec $(TARGET_DIR)/usr/sbin/nuubos-kexec
endef

$(eval $(generic-package))
