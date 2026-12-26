################################################################################
#
# gl-nuubos-shim
#
################################################################################

# Desktop GL -> GLES thin shim for PortMaster ports (PR #57 by buffgwen,
# docs/dev/gl-shim.md). Only the aarch64 build is in the image; the armhf
# build ships in the downloadable 32-bit runtime (tools/armhf-runtime), so
# the image build needs no second compiler.
GL_NUUBOS_SHIM_VERSION = 0.1.1
GL_NUUBOS_SHIM_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/gl-nuubos-shim/src
GL_NUUBOS_SHIM_SITE_METHOD = local
GL_NUUBOS_SHIM_LICENSE = GPL-3.0+
GL_NUUBOS_SHIM_LICENSE_FILES = LICENSE
GL_NUUBOS_SHIM_DEPENDENCIES = mesa3d

define GL_NUUBOS_SHIM_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -shared -fPIC \
		-std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Wno-unused-parameter \
		-fvisibility=hidden $(@D)/nuubos_gl_shim.c \
		-o $(@D)/libgl_nuubos_shim.so -ldl -lpthread -lm
	# libGL.so.1 for programs linked against it (GLX ports, BIND_NOW): no
	# code, only its dependencies, the shim first so its wrappers win and
	# Mesa's GLES/EGL behind it for every other entry point at load time
	# (docs/dev/gl-shim.md "GLX").
	# glvnd's libGLX.so.0 / libOpenGL.so.0 (ports built on Ubuntu, and
	# the compat libGLU / Qt6OpenGL) are the same: glvnd's own would
	# dispatch to a vendor library nuubOS does not have.
	printf '/* libGL.so.1: dependencies only */\n' > $(@D)/libgl_wrap.c
	for so in libGL.so.1 libGLX.so.0 libOpenGL.so.0; do \
		$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -shared -fPIC \
			$(@D)/libgl_wrap.c -o $(@D)/$$so -Wl,-soname,$$so \
			-Wl,--no-as-needed -L$(@D) -l:libgl_nuubos_shim.so -lGLESv2 -lEGL \
			|| exit 1; \
	done
endef

# LD_PRELOAD by SONAME (bash-env.sh) resolves through each ABI's own ld.so:
# /usr/lib here, /usr/lib/arm-linux-gnueabihf inside the 32-bit runtime.
# libGL.so.1, libGLX.so.0, libOpenGL.so.0 (DT_NEEDED of desktop GL ports
# without a bundled gl4es): the shim supplies the desktop GL and GLX entry
# points. Nothing else in the image uses them. tools/ports-compat/lock.sh
# skips sonames the system has, so the compat set takes no glvnd.
define GL_NUUBOS_SHIM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libgl_nuubos_shim.so \
		$(TARGET_DIR)/usr/lib/libgl_nuubos_shim.so
	for so in libGL.so.1 libGLX.so.0 libOpenGL.so.0; do \
		rm -f $(TARGET_DIR)/usr/lib/$$so; \
		$(INSTALL) -D -m 0755 $(@D)/$$so $(TARGET_DIR)/usr/lib/$$so || exit 1; \
	done
endef

$(eval $(generic-package))
