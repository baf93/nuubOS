################################################################################
#
# nuubos-card-busybox
#
################################################################################

# The source is the system's busybox: same version, same file in dl/.
NUUBOS_CARD_BUSYBOX_VERSION = $(BUSYBOX_VERSION)
NUUBOS_CARD_BUSYBOX_SITE = $(BUSYBOX_SITE)
NUUBOS_CARD_BUSYBOX_SOURCE = $(BUSYBOX_SOURCE)
NUUBOS_CARD_BUSYBOX_DL_SUBDIR = busybox
NUUBOS_CARD_BUSYBOX_LICENSE = GPL-2.0
NUUBOS_CARD_BUSYBOX_LICENSE_FILES = LICENSE
NUUBOS_CARD_BUSYBOX_CONFIG = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-card-busybox/busybox.config
NUUBOS_CARD_BUSYBOX_MAKE = $(TARGET_MAKE_ENV) $(MAKE) -C $(@D) \
	ARCH=arm CROSS_COMPILE="$(TARGET_CROSS)" CC="$(TARGET_CC)"

# Nothing but our lines. busybox's oldconfig keeps the first value of an
# option: ours go in front of allnoconfig's.
define NUUBOS_CARD_BUSYBOX_CONFIGURE_CMDS
	$(NUUBOS_CARD_BUSYBOX_MAKE) allnoconfig
	{ cat $(NUUBOS_CARD_BUSYBOX_CONFIG); echo '# CONFIG_SH_IS_ASH is not set'; cat $(@D)/.config; } > $(@D)/.config.ours
	mv $(@D)/.config.ours $(@D)/.config
	yes "" | $(NUUBOS_CARD_BUSYBOX_MAKE) oldconfig
	while read -r line; do grep -qx "$$line" $(@D)/.config || \
		{ echo "nuubos-card-busybox: not taken: $$line"; exit 1; }; done < $(NUUBOS_CARD_BUSYBOX_CONFIG)
endef

define NUUBOS_CARD_BUSYBOX_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) -fomit-frame-pointer -fno-stack-protector -Wall -Wextra -Werror \
		-c $(NUUBOS_CARD_BUSYBOX_PKGDIR)/old-kernel.c -o $(@D)/old-kernel.o
	rm -f $(@D)/busybox $(@D)/busybox_unstripped
	CFLAGS_busybox="$(@D)/old-kernel.o" $(NUUBOS_CARD_BUSYBOX_MAKE) busybox
endef

define NUUBOS_CARD_BUSYBOX_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/busybox $(TARGET_DIR)/usr/share/nuubos/card/nuubos/busybox
endef

$(eval $(generic-package))
