################################################################################
#
# nuubos-armhf-runtime
#
################################################################################

# The 32-bit runtime for PortMaster ports in the image (docs/dev/ports-armhf.md;
# user decision 2026-12-13, nightly 2: preinstalled instead of downloaded).
# The squashfs published by tools/armhf-runtime/publish.sh, pinned by its
# SHA-256 (.hash). Its corresponding sources are the Ubuntu source packages
# of tools/armhf-runtime/packages.lock, already in the shared SourceForge
# sources/ folder: tools/ota/legal-sources.py lists them for the image.
# The version must match NUUBOS_PORTS_ARMHF_FILE (nuubos-ports.mk).
NUUBOS_ARMHF_RUNTIME_VERSION = 3
NUUBOS_ARMHF_RUNTIME_SITE = https://downloads.sourceforge.net/project/nuubos/runtime
NUUBOS_ARMHF_RUNTIME_SOURCE = nuubos-armhf-runtime-$(NUUBOS_ARMHF_RUNTIME_VERSION).squashfs
NUUBOS_ARMHF_RUNTIME_LICENSE = LGPL-2.1+, GPL-2.0+, GPL-3.0+, MIT, BSD-3-Clause, Apache-2.0 with LLVM exception (Ubuntu copyright files)
# Every copyright file inside runtime 2 (unsquashfs -l).
NUUBOS_ARMHF_RUNTIME_LICENSE_FILES = \
	usr/share/doc/libapparmor1/copyright \
	usr/share/doc/libasound2t64/copyright \
	usr/share/doc/libasyncns0/copyright \
	usr/share/doc/libbrotli1/copyright \
	usr/share/doc/libbsd0/copyright \
	usr/share/doc/libbz2-1.0/copyright \
	usr/share/doc/libc6/copyright \
	usr/share/doc/libcap2/copyright \
	usr/share/doc/libdb5.3t64/copyright \
	usr/share/doc/libdbus-1-3/copyright \
	usr/share/doc/libdecor-0-0/copyright \
	usr/share/doc/libdeflate0/copyright \
	usr/share/doc/libdrm-amdgpu1/copyright \
	usr/share/doc/libdrm2/copyright \
	usr/share/doc/libedit2/copyright \
	usr/share/doc/libegl-mesa0/copyright \
	usr/share/doc/libegl1/copyright \
	usr/share/doc/libelf1t64/copyright \
	usr/share/doc/libexpat1/copyright \
	usr/share/doc/libffi8/copyright \
	usr/share/doc/libflac12t64/copyright \
	usr/share/doc/libfluidsynth3/copyright \
	usr/share/doc/libfontconfig1/copyright \
	usr/share/doc/libfreetype6/copyright \
	usr/share/doc/libgbm1/copyright \
	usr/share/doc/libgcrypt20/copyright \
	usr/share/doc/libgl-nuubos-shim/copyright \
	usr/share/doc/libgl1-mesa-dri/copyright \
	usr/share/doc/libgles2/copyright \
	usr/share/doc/libglib2.0-0t64/copyright \
	usr/share/doc/libglvnd0/copyright \
	usr/share/doc/libgpg-error0/copyright \
	usr/share/doc/libgraphite2-3/copyright \
	usr/share/doc/libharfbuzz0b/copyright \
	usr/share/doc/libicu74/copyright \
	usr/share/doc/libinstpatch-1.0-2/copyright \
	usr/share/doc/libjack-jackd2-0/copyright \
	usr/share/doc/libjbig0/copyright \
	usr/share/doc/libjpeg-turbo8/copyright \
	usr/share/doc/libjxr0t64/copyright \
	usr/share/doc/liblerc4/copyright \
	usr/share/doc/libllvm20/copyright \
	usr/share/doc/liblz4-1/copyright \
	usr/share/doc/liblzma5/copyright \
	usr/share/doc/libmad0/copyright \
	usr/share/doc/libmd0/copyright \
	usr/share/doc/libmikmod3/copyright \
	usr/share/doc/libmodplug1/copyright \
	usr/share/doc/libmp3lame0/copyright \
	usr/share/doc/libmpg123-0t64/copyright \
	usr/share/doc/libogg0/copyright \
	usr/share/doc/libopenal1/copyright \
	usr/share/doc/libopenjp2-7/copyright \
	usr/share/doc/libopus0/copyright \
	usr/share/doc/libopusfile0/copyright \
	usr/share/doc/libpcre2-8-0/copyright \
	usr/share/doc/libpipewire-0.3-0t64/copyright \
	usr/share/doc/libpng16-16t64/copyright \
	usr/share/doc/libpulse0/copyright \
	usr/share/doc/libreadline8t64/copyright \
	usr/share/doc/libsamplerate0/copyright \
	usr/share/doc/libsdl-image1.2/copyright \
	usr/share/doc/libsdl-mixer1.2/copyright \
	usr/share/doc/libsdl1.2debian/copyright \
	usr/share/doc/libsdl2-2.0-0/copyright \
	usr/share/doc/libsdl2-gfx-1.0-0/copyright \
	usr/share/doc/libsdl2-image-2.0-0/copyright \
	usr/share/doc/libsdl2-mixer-2.0-0/copyright \
	usr/share/doc/libsdl2-net-2.0-0/copyright \
	usr/share/doc/libsdl2-ttf-2.0-0/copyright \
	usr/share/doc/libsensors5/copyright \
	usr/share/doc/libsharpyuv0/copyright \
	usr/share/doc/libsndfile1/copyright \
	usr/share/doc/libsndio7.0/copyright \
	usr/share/doc/libsystemd0/copyright \
	usr/share/doc/libtiff6/copyright \
	usr/share/doc/libtinfo6/copyright \
	usr/share/doc/libuuid1/copyright \
	usr/share/doc/libvorbis0a/copyright \
	usr/share/doc/libvorbisenc2/copyright \
	usr/share/doc/libvorbisfile3/copyright \
	usr/share/doc/libwayland-client0/copyright \
	usr/share/doc/libwayland-cursor0/copyright \
	usr/share/doc/libwayland-egl1/copyright \
	usr/share/doc/libwebp7/copyright \
	usr/share/doc/libwebpdemux2/copyright \
	usr/share/doc/libwebpmux3/copyright \
	usr/share/doc/libx11-6/copyright \
	usr/share/doc/libx11-xcb1/copyright \
	usr/share/doc/libxau6/copyright \
	usr/share/doc/libxcb-dri3-0/copyright \
	usr/share/doc/libxcb-present0/copyright \
	usr/share/doc/libxcb-randr0/copyright \
	usr/share/doc/libxcb-shm0/copyright \
	usr/share/doc/libxcb-sync1/copyright \
	usr/share/doc/libxcb-xfixes0/copyright \
	usr/share/doc/libxcb1/copyright \
	usr/share/doc/libxcursor1/copyright \
	usr/share/doc/libxdmcp6/copyright \
	usr/share/doc/libxext6/copyright \
	usr/share/doc/libxfixes3/copyright \
	usr/share/doc/libxi6/copyright \
	usr/share/doc/libxkbcommon0/copyright \
	usr/share/doc/libxml2/copyright \
	usr/share/doc/libxrandr2/copyright \
	usr/share/doc/libxrender1/copyright \
	usr/share/doc/libxshmfence1/copyright \
	usr/share/doc/libxss1/copyright \
	usr/share/doc/libzstd1/copyright \
	usr/share/doc/mesa-libgallium/copyright \
	usr/share/doc/zlib1g/copyright
NUUBOS_ARMHF_RUNTIME_DEPENDENCIES = host-squashfs
NUUBOS_ARMHF_RUNTIME_LIBDIR = /usr/lib/nuubos/armhf

# Only the licence texts are unpacked: the image carries the squashfs as it
# is (portsd mounts it for a port session).
define NUUBOS_ARMHF_RUNTIME_EXTRACT_CMDS
	rm -rf $(@D)/x
	$(HOST_DIR)/bin/unsquashfs -n -d $(@D)/x $(NUUBOS_ARMHF_RUNTIME_DL_DIR)/$(NUUBOS_ARMHF_RUNTIME_SOURCE) \
		'usr/share/doc' >/dev/null
	cp -a $(@D)/x/usr $(@D)/
endef

# One version in the image: the one before goes (80 MB).
define NUUBOS_ARMHF_RUNTIME_INSTALL_TARGET_CMDS
	rm -f $(TARGET_DIR)$(NUUBOS_ARMHF_RUNTIME_LIBDIR)/nuubos-armhf-runtime-*.squashfs
	$(INSTALL) -D -m 0644 $(NUUBOS_ARMHF_RUNTIME_DL_DIR)/$(NUUBOS_ARMHF_RUNTIME_SOURCE) \
		$(TARGET_DIR)$(NUUBOS_ARMHF_RUNTIME_LIBDIR)/$(NUUBOS_ARMHF_RUNTIME_SOURCE)
	rm -rf $(TARGET_DIR)/usr/share/licenses/nuubos-armhf-runtime
	mkdir -p $(TARGET_DIR)/usr/share/licenses/nuubos-armhf-runtime
	cp -a $(@D)/usr/share/doc/. $(TARGET_DIR)/usr/share/licenses/nuubos-armhf-runtime/
endef

$(eval $(generic-package))
