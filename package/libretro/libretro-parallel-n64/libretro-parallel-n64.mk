################################################################################
#
# libretro-parallel-n64
#
################################################################################

# ParaLLEl N64 (Nintendo 64): lighter than Mupen64Plus-Next on Mali-G31
# (gln64/Glide64/Rice renderers on GLES3). Left out: the Vulkan ParaLLEl
# RDP/RSP and the bundled GLideN64 (desktop GL headers; Mupen64Plus-Next
# already provides GLideN64). Pinned upstream commit; part of the default
# H700 core matrix (package/libretro/README.md).
LIBRETRO_PARALLEL_N64_VERSION = c994dee138110a7386e3539d94222c14730a2a50
LIBRETRO_PARALLEL_N64_SITE = $(call github,libretro,parallel-n64,$(LIBRETRO_PARALLEL_N64_VERSION))
LIBRETRO_PARALLEL_N64_LICENSE = GPL-2.0
LIBRETRO_PARALLEL_N64_LICENSE_FILES = mupen64plus-core/LICENSES
LIBRETRO_PARALLEL_N64_DEPENDENCIES = libgles libretro-core-info

define LIBRETRO_PARALLEL_N64_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(LIBRETRO_CORE_ENV) $(MAKE) -C $(@D) -f Makefile \
		$(LIBRETRO_CORE_MAKE_OPTS) FORCE_GLES=1 GLES3=1 ARCH=aarch64 \
		HAVE_PARALLEL=0 HAVE_PARALLEL_RSP=0 HAVE_GLIDEN64=0 GIT_VERSION=" $(LIBRETRO_PARALLEL_N64_VERSION)"
endef

# Upstream ParaLLEl N64 as it is (the N64 default): since c994dee upstream
# hands the audio over like our former patch 0001 did, so the core lost its
# -nuubOS name (emulation.md, naming; emud maps parallel_n64_nuubos). The
# buildbot's build of the same id crashes with GLES (unsupported-cores.conf):
# the bundled one always wins. The rm drops the files of the old name.
define LIBRETRO_PARALLEL_N64_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/parallel_n64_libretro.so \
		$(TARGET_DIR)/usr/lib/libretro/parallel_n64_libretro.so
	rm -f $(TARGET_DIR)/usr/lib/libretro/parallel_n64_nuubos_libretro.so \
		$(TARGET_DIR)/usr/share/libretro/info/parallel_n64_nuubos_libretro.info
endef

$(eval $(generic-package))
