################################################################################
#
# nuubos-ports
#
################################################################################

NUUBOS_PORTS_VERSION = 0.1.0
NUUBOS_PORTS_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-ports/src
NUUBOS_PORTS_SITE_METHOD = local
NUUBOS_PORTS_LICENSE = GPL-3.0+
NUUBOS_PORTS_LICENSE_FILES = LICENSE
NUUBOS_PORTS_DEPENDENCIES = nuubos-notify bubblewrap python3 sdl2 sdl2_image sdl2_ttf sdl2_mixer sdl2_gfx openal libvorbis \
	libtheora libcurl openssl

# The downloadable 32-bit runtime (docs/dev/ports-armhf.md): its file on
# SourceForge (runtime/) and SHA-256, from tools/armhf-runtime/build.sh.
NUUBOS_PORTS_ARMHF_FILE = nuubos-armhf-runtime-2.squashfs
NUUBOS_PORTS_ARMHF_SHA256 = 8567a734e59791df86924f37b8d52ef2cf5bf4d69f773021c95ec2606c63e624
NUUBOS_PORTS_ARMHF_SIZE = 80211968
NUUBOS_PORTS_ARMHF_DEFS = -DARMHF_RUNTIME_FILE='"$(NUUBOS_PORTS_ARMHF_FILE)"' \
	-DARMHF_RUNTIME_SHA256='"$(NUUBOS_PORTS_ARMHF_SHA256)"' \
	-DARMHF_RUNTIME_SIZE=$(NUUBOS_PORTS_ARMHF_SIZE)ULL

define NUUBOS_PORTS_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		$(NUUBOS_PORTS_ARMHF_DEFS) $(@D)/portsd.c -o $(@D)/nuubos-portsd
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror \
		$(@D)/portsctl.c -o $(@D)/nuubos-portsctl
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		$(@D)/ports-mount.c -o $(@D)/nuubos-ports-mount
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		$(NUUBOS_PORTS_ARMHF_DEFS) $(@D)/portmaster-get.c -o $(@D)/nuubos-portmaster-get -lcurl -lcrypto
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		$(@D)/ports-move.c -o $(@D)/nuubos-ports-move
endef

# Port scripts expect /roms/ports (PortMaster's default layout); USERDATA
# holds the ROM folders on nuubOS.
define NUUBOS_PORTS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/nuubos-portsd $(TARGET_DIR)/usr/sbin/nuubos-portsd
	$(INSTALL) -D -m 0755 $(@D)/nuubos-portsctl $(TARGET_DIR)/usr/bin/nuubos-portsctl
	$(INSTALL) -D -m 0755 $(@D)/nuubos-portmaster-get \
		$(TARGET_DIR)/usr/lib/nuubos/nuubos-portmaster-get
	$(INSTALL) -D -m 0755 $(@D)/nuubos-ports-move $(TARGET_DIR)/usr/lib/nuubos/nuubos-ports-move
	$(INSTALL) -D -m 0755 $(@D)/nuubos-ports-mount $(TARGET_DIR)/usr/lib/nuubos/ports/bin/mount
	ln -sfn mount $(TARGET_DIR)/usr/lib/nuubos/ports/bin/umount
	$(INSTALL) -D -m 0644 $(@D)/portmaster/mod_nuubOS.txt \
		$(TARGET_DIR)/usr/share/nuubos/ports/mod_nuubOS.txt
	$(INSTALL) -D -m 0644 $(@D)/portmaster/bash-env.sh \
		$(TARGET_DIR)/usr/lib/nuubos/ports/bash-env.sh
	# libxkbcommon's compose table: Godot 4.6 and later crash without one.
	$(INSTALL) -D -m 0644 $(@D)/x11-locale/compose.dir \
		$(TARGET_DIR)/usr/share/X11/locale/compose.dir
	$(INSTALL) -D -m 0644 $(@D)/x11-locale/Compose \
		$(TARGET_DIR)/usr/share/X11/locale/en_US.UTF-8/Compose
	$(INSTALL) -D -m 0755 $(@D)/S49nuubos-portsd $(TARGET_DIR)/etc/init.d/S49nuubos-portsd
	$(INSTALL) -D -m 0755 $(@D)/57-ports \
		$(TARGET_DIR)/usr/lib/nuubos/lifecycle-hooks/pre-power.d/57-ports
	$(INSTALL) -D -m 0644 $(@D)/app/portmaster.app \
		$(TARGET_DIR)/usr/share/nuubos/applications/portmaster.app
	# Third-party applications downloaded on request (KOReader, 4.14):
	# the helper, the manifest, the icon and the launcher; no copy.
	$(INSTALL) -D -m 0755 $(@D)/app-get.py $(TARGET_DIR)/usr/lib/nuubos/nuubos-app-get
	$(INSTALL) -D -m 0644 $(@D)/app/koreader.app \
		$(TARGET_DIR)/usr/share/nuubos/applications/koreader.app
	$(INSTALL) -D -m 0644 $(@D)/app/koreader.png \
		$(TARGET_DIR)/usr/share/nuubos/applications/icons/koreader.png
	$(INSTALL) -D -m 0755 $(@D)/app/koreader.sh $(TARGET_DIR)/usr/lib/nuubos/apps/koreader.sh
	$(INSTALL) -D -m 0644 -t $(TARGET_DIR)/usr/lib/nuubos/apps/koreader-plugins/nuubos.koplugin \
		$(@D)/app/koreader-plugins/nuubos.koplugin/_meta.lua \
		$(@D)/app/koreader-plugins/nuubos.koplugin/main.lua
	ln -sfn /userdata/roms $(TARGET_DIR)/roms
	# PortMaster's LOVE 11.5 runtime links libtheoradec.so.1 (libtheora
	# 1.1); 1.2 renamed it .so.2 and keeps every th_* symbol it uses
	# under the same libtheoradec_1.0 version.
	ln -sfn libtheoradec.so.2 $(TARGET_DIR)/usr/lib/libtheoradec.so.1
	# 32-bit ports: mount points of the downloadable runtime (portsd binds
	# it there in the sandbox only) and the loader armhf ELFs name in
	# PT_INTERP. The empty directory also tells PortMaster the console
	# runs armhf ports, so they can be installed before the download.
	$(INSTALL) -d -m 0755 $(TARGET_DIR)/usr/lib/arm-linux-gnueabihf \
		$(TARGET_DIR)/usr/share/glvnd/egl_vendor.d
	ln -sfn /usr/lib/arm-linux-gnueabihf/ld-linux-armhf.so.3 \
		$(TARGET_DIR)/lib/ld-linux-armhf.so.3
endef

$(eval $(generic-package))
