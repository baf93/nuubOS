################################################################################
#
# libretro-freej2me-plus
#
################################################################################

# FreeJ2ME-Plus (J2ME / Java ME), stable 1.53. Pinned upstream commit; part
# of the default H700 core matrix (package/libretro/README.md). The core
# starts freej2me_plus-lr.jar, which is built here from the same sources and
# run by the OpenJDK JRE in the image. (devel after 1.53, 72e8e72, crashes at
# libretro startup: Mobile.config.loadSystemSettings() is called before
# Mobile.setPlatform() creates it.)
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

$(eval $(generic-package))
