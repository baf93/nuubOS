################################################################################
#
# gl-nuubos-shim
#
################################################################################

# Desktop GL -> GLES thin shim for PortMaster ports (PR #57 by buffgwen,
# docs/dev/gl-shim.md). Only the aarch64 build is in the image; the armhf
# build ships in the downloadable 32-bit runtime (tools/armhf-runtime), so
# the image build needs no second compiler.
GL_NUUBOS_SHIM_VERSION = 0.1.0
GL_NUUBOS_SHIM_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/gl-nuubos-shim/src
GL_NUUBOS_SHIM_SITE_METHOD = local
GL_NUUBOS_SHIM_LICENSE = GPL-3.0+
GL_NUUBOS_SHIM_LICENSE_FILES = LICENSE

define GL_NUUBOS_SHIM_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) -shared -fPIC \
		-std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Wno-unused-parameter \
		-fvisibility=hidden $(@D)/nuubos_gl_shim.c \
		-o $(@D)/libgl_nuubos_shim.so -ldl -lpthread -lm
endef

# LD_PRELOAD by SONAME (bash-env.sh) resolves through each ABI's own ld.so:
# /usr/lib here, /usr/lib/arm-linux-gnueabihf inside the 32-bit runtime.
# libGL.so.1 (DT_NEEDED of desktop GL ports without a bundled gl4es): the
# shim supplies the desktop GL entry points; no GLX. Nothing else in the
# image uses libGL.
define GL_NUUBOS_SHIM_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/libgl_nuubos_shim.so \
		$(TARGET_DIR)/usr/lib/libgl_nuubos_shim.so
	ln -sfn libgl_nuubos_shim.so $(TARGET_DIR)/usr/lib/libGL.so.1
endef

$(eval $(generic-package))
