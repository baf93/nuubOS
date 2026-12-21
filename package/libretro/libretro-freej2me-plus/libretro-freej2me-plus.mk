################################################################################
#
# libretro-freej2me-plus
#
################################################################################

# FreeJ2ME-Plus (J2ME / Java ME), stable 1.53. Pinned upstream commit; part
# of the default H700 core matrix (package/libretro/README.md). The core
# starts freej2me_plus-lr.jar, which is built here from the same sources and
# run by a minimal OpenJDK jlink runtime (java.base, java.desktop) in the
# image. (devel after 1.53, 72e8e72, crashes at libretro startup:
# Mobile.config.loadSystemSettings() is called before Mobile.setPlatform()
# creates it.)
LIBRETRO_FREEJ2ME_PLUS_VERSION = 52b25f75824d247c23e352625be45157bfe87620
LIBRETRO_FREEJ2ME_PLUS_SITE = $(call github,TASEmulators,freej2me-plus,$(LIBRETRO_FREEJ2ME_PLUS_VERSION))
LIBRETRO_FREEJ2ME_PLUS_LICENSE = GPL-3.0+, BSD-3-Clause (ObjectWeb ASM)
LIBRETRO_FREEJ2ME_PLUS_LICENSE_FILES = LICENSE
LIBRETRO_FREEJ2ME_PLUS_DEPENDENCIES = host-openjdk-bin openjdk libretro-core-info

define LIBRETRO_FREEJ2ME_PLUS_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LIBRETRO_CORE_ENV) $(MAKE) -C $(@D)/src/libretro \
		$(LIBRETRO_CORE_MAKE_OPTS)
	rm -rf $(@D)/nuubos-build
	mkdir -p $(@D)/nuubos-build/classes $(@D)/nuubos-build/stage
	find $(@D)/src/org/objectweb/asm -name '*.java' ! -path '*/tree/*' \
		| sort > $(@D)/nuubos-build/asm-sources.txt
	$(HOST_DIR)/lib/jvm/bin/javac -nowarn -encoding UTF-8 -source 8 -target 8 \
		-d $(@D)/nuubos-build/classes @$(@D)/nuubos-build/asm-sources.txt
	find $(@D)/src -name '*.java' \
		! -path '$(@D)/src/org/objectweb/*' \
		! -path '$(@D)/src/libretro/*' \
		! -path '$(@D)/src/win32pad/*' \
		| sort > $(@D)/nuubos-build/main-sources.txt
	$(HOST_DIR)/lib/jvm/bin/javac -nowarn -encoding UTF-8 -source 8 -target 8 \
		-classpath $(@D)/nuubos-build/classes -d $(@D)/nuubos-build/classes \
		@$(@D)/nuubos-build/main-sources.txt
	cp -a $(@D)/nuubos-build/classes/. $(@D)/nuubos-build/stage/
	rm -f $(@D)/nuubos-build/stage/org/recompile/freej2me/FJGUI*.class \
		$(@D)/nuubos-build/stage/org/recompile/freej2me/FreeJ2ME*.class \
		$(@D)/nuubos-build/stage/org/recompile/freej2me/ScreenShot*.class
	rm -rf $(@D)/nuubos-build/stage/org/recompile/freej2me/gamepad \
		$(@D)/nuubos-build/stage/org/recompile/freej2me/debug
	cp -a $(@D)/resources/. $(@D)/nuubos-build/stage/
	cp -a $(@D)/META-INF $(@D)/nuubos-build/stage/
	printf 'Manifest-Version: 1.0\nMain-Class: org.recompile.freej2me.Libretro\nImplementation-Title: FreeJ2ME-Plus\n\n' \
		> $(@D)/nuubos-build/MANIFEST.MF
	$(HOST_DIR)/lib/jvm/bin/jar cfm $(@D)/nuubos-build/freej2me_plus-lr.jar \
		$(@D)/nuubos-build/MANIFEST.MF -C $(@D)/nuubos-build/stage .
endef

define LIBRETRO_FREEJ2ME_PLUS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/src/libretro/freej2me_plus_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/freej2me_plus_libretro.so
	$(INSTALL) -D -m 0644 $(@D)/src/libretro/freej2me_plus_libretro.info \
		$(TARGET_DIR)/usr/share/libretro/info/freej2me_plus_libretro.info
	$(INSTALL) -D -m 0644 $(@D)/nuubos-build/freej2me_plus-lr.jar \
		$(TARGET_DIR)/usr/share/nuubos/emulation/freej2me/freej2me_plus-lr.jar
endef

# Buildroot's openjdk package selects CUPS unconditionally: OpenJDK needs
# its headers to build, while java.desktop only dlopen()s libcups when
# something prints. nuubOS has no printing (user decision 2026-12-21), so
# nothing of CUPS stays in the image: daemon, init script, USB printer
# rules, tools, filters, config and libraries (every file CUPS's own
# .files-list.txt names), removed at finalize so a later CUPS reinstall
# cannot bring them back.
define LIBRETRO_FREEJ2ME_PLUS_REMOVE_CUPS
	sed -n 's/^[^,]*,//p' $(CUPS_DIR)/.files-list.txt 2>/dev/null | \
		while read -r f; do rm -f "$(TARGET_DIR)/$$f"; done
	rm -f $(TARGET_DIR)/etc/init.d/S81cupsd \
		$(TARGET_DIR)/lib/udev/rules.d/70-usb-printers.rules \
		$(TARGET_DIR)/usr/share/dbus-1/system.d/cups.conf \
		$(TARGET_DIR)/usr/lib/libcups*.so* $(TARGET_DIR)/usr/lib/libcupsimage*.so*
	rm -rf $(TARGET_DIR)/etc/cups $(TARGET_DIR)/usr/lib/cups \
		$(TARGET_DIR)/usr/share/cups $(TARGET_DIR)/var/cache/cups \
		$(TARGET_DIR)/var/log/cups $(TARGET_DIR)/var/spool/cups \
		$(TARGET_DIR)/var/run/cups $(TARGET_DIR)/usr/share/doc/cups
endef
LIBRETRO_FREEJ2ME_PLUS_TARGET_FINALIZE_HOOKS += LIBRETRO_FREEJ2ME_PLUS_REMOVE_CUPS

# OpenJDK's legacy JRE image is ~150 MiB; the FreeJ2ME-Plus jar needs only
# java.base and java.desktop (jdeps). Link a minimal runtime from the target
# jmods using the host OpenJDK's jlink (same version as the target, see
# BR2_PACKAGE_OPENJDK_VERSION_*), replacing the legacy JRE installed by
# openjdk, and refresh /usr/bin symlinks for the files the runtime has.
define LIBRETRO_FREEJ2ME_PLUS_JLINK_RUNTIME
	rm -rf $(TARGET_DIR)/usr/lib/jvm
	$(HOST_DIR)/lib/jvm/bin/jlink \
		--module-path $(OPENJDK_DIR)/build/linux-*-release/images/jmods \
		--add-modules java.base,java.desktop \
		--strip-debug --no-header-files --no-man-pages \
		--compress=zip-6 \
		--output $(TARGET_DIR)/usr/lib/jvm
	for f in $(TARGET_DIR)/usr/bin/*; do \
		if [ -L "$$f" ] && [ "$$(readlink "$$f")" = "../../usr/lib/jvm/bin/$${f##*/}" ]; then rm -f "$$f"; fi; \
	done
	for f in $(TARGET_DIR)/usr/lib/jvm/bin/*; do \
		ln -sf ../../usr/lib/jvm/bin/$${f##*/} $(TARGET_DIR)/usr/bin/$${f##*/}; \
	done
endef
LIBRETRO_FREEJ2ME_PLUS_TARGET_FINALIZE_HOOKS += LIBRETRO_FREEJ2ME_PLUS_JLINK_RUNTIME

$(eval $(generic-package))
