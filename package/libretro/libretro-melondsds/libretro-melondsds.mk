################################################################################
#
# libretro-melondsds
#
################################################################################

# melonDS-nuubOS (melonds_nuubos): melonDS DS on melonDS 1.x with the
# nuubOS H700 patches (nightly 3, GitHub #34: the 0.9.5 based libretro fork
# that melonDS-nuubOS was before drew NSMB's coin bubbles solid blue; it is
# gone). Software 3D renderer, ARM64 JIT. Its library name is already
# "melonDS-nuubOS" (patch 0001); the .info comes from upstream melonDS's,
# like the old core's, so the user's RetroArch folders keep their name.
# Pinned release; its CMake FetchContent dependencies
# are pinned to the commits v1.4.0 asks for and extracted where FetchContent
# expects them (FETCHCONTENT_BASE_DIR/<name>-src), fully disconnected.
LIBRETRO_MELONDSDS_VERSION = 1.4.0
LIBRETRO_MELONDSDS_SITE = $(call github,JesseTG,melonds-ds,v$(LIBRETRO_MELONDSDS_VERSION))
LIBRETRO_MELONDSDS_LICENSE = GPL-3.0+
LIBRETRO_MELONDSDS_LICENSE_FILES = LICENSE
# core-info file to derive melonds_nuubos_libretro.info from
LIBRETRO_MELONDSDS_DEPENDENCIES = libretro-core-info
LIBRETRO_MELONDSDS_SUPPORTS_IN_SOURCE_BUILD = NO

# name|github owner/repo|commit (the FetchContent name, lower case)
LIBRETRO_MELONDSDS_DEPS = \
	melonds|JesseTG/melonDS|16f127dbb587a73371827ce79689c5d237c4b59b \
	libretro-common|libretro/libretro-common|fa8a1b572a444fcb552007019f8caf68281108aa \
	embed-binaries|andoalon/embed-binaries|078b62beba97e8192c99bfb16d5e17220cfc7598 \
	glm|g-truc/glm|6f14f4792a0cde5d0cf2c910506724d61cb95834 \
	libslirp|JesseTG/libslirp-mirror|e61dbd459c8c06607b3a84694489427e8ec60f17 \
	pntr|robloach/pntr|a47fe167703b0ac3bfad00785b20b0dce6712509 \
	fmt|fmtlib/fmt|1be298e1bd68957e4cd352e1f676f00e07dcfb57 \
	yamc|yohhoy/yamc|4e015a7e8eb0d61c34e6928676c8c78881a72d73 \
	span-lite|martinmoene/span-lite|f63fe2974943b5f555b928b10d910e457fbb93d4 \
	date|HowardHinnant/date|179a6b921ccd6179b5b04dce812a89f71a51b4df \
	zlib|madler/zlib|da607da739fa6047df13e66a2af6b8bec7c2a498

LIBRETRO_MELONDSDS_EXTRA_DOWNLOADS = $(foreach d,$(LIBRETRO_MELONDSDS_DEPS),\
	https://github.com/$(word 2,$(subst |, ,$(d)))/archive/$(word 3,$(subst |, ,$(d))).tar.gz)

LIBRETRO_MELONDSDS_DEPS_DIR = $(@D)/deps

define LIBRETRO_MELONDSDS_EXTRACT_DEPS
	$(foreach d,$(LIBRETRO_MELONDSDS_DEPS),\
		mkdir -p $(LIBRETRO_MELONDSDS_DEPS_DIR)/$(word 1,$(subst |, ,$(d)))-src && \
		gzip -dc $(LIBRETRO_MELONDSDS_DL_DIR)/$(word 3,$(subst |, ,$(d))).tar.gz | \
		$(TAR) --strip-components=1 \
			-C $(LIBRETRO_MELONDSDS_DEPS_DIR)/$(word 1,$(subst |, ,$(d)))-src $(TAR_OPTIONS) - && ) true
endef
LIBRETRO_MELONDSDS_POST_EXTRACT_HOOKS += LIBRETRO_MELONDSDS_EXTRACT_DEPS

# Our melonDS core patches (package/libretro/libretro-melondsds/melonds/)
# go on the vendored melonDS tree; the top-level *.patch files are the
# usual Buildroot patches for the melonDS DS frontend.
define LIBRETRO_MELONDSDS_PATCH_MELONDS
	$(foreach p,$(sort $(wildcard $(LIBRETRO_MELONDSDS_PKGDIR)/melonds/*.patch)),\
		$(APPLY_PATCHES) $(LIBRETRO_MELONDSDS_DEPS_DIR)/melonds-src \
			$(dir $(p)) $(notdir $(p)) || exit 1;)
endef
LIBRETRO_MELONDSDS_POST_PATCH_HOOKS += LIBRETRO_MELONDSDS_PATCH_MELONDS

# Profile-guided optimisation, as for libretro-melonds (docs/dev/
# emulation.md "melonDS PGO"): pgo/ holds the GCC counters of the
# instrumented build trained on the device; they match these sources and
# flags only, so retrain after a patch that touches a hot path or a
# compiler bump (a changed function only loses its profile, with a
# warning). NUUBOS_MELONDSDS_PGO=generate builds the instrumented core
# (counters to /tmp/nuubos-pgo on the device when RetroArch exits; ~8 fps,
# never ship it). The counter files are named after the full object
# paths (/workspace/output/... in the Docker build; the melonDS core
# builds outside the CMake build dir, so no prefix is stripped).
# Training: the temporary QA test EMU-94 (QA profile, see emulation.md).
# (not via _PKGDIR: that is only set by the cmake-package eval below,
# after this test)
LIBRETRO_MELONDSDS_PGO_DIR = $(BR2_EXTERNAL_NUUBOS_PATH)/package/libretro/libretro-melondsds/pgo
ifeq ($(NUUBOS_MELONDSDS_PGO),generate)
LIBRETRO_MELONDSDS_PGO_FLAGS = \
	-fprofile-generate=/tmp/nuubos-pgo \
	-fprofile-update=prefer-atomic
else ifneq ($(wildcard $(LIBRETRO_MELONDSDS_PGO_DIR)),)
LIBRETRO_MELONDSDS_PGO_FLAGS = \
	-fprofile-use=$(LIBRETRO_MELONDSDS_PGO_DIR) \
	-fprofile-partial-training \
	-Wno-missing-profile \
	-Wno-error=coverage-mismatch
endif

# FETCHCONTENT_SOURCE_DIR_<NAME>: upper case, '-' -> '_'.
LIBRETRO_MELONDSDS_CONF_OPTS = \
	-DFETCHCONTENT_FULLY_DISCONNECTED=ON \
	-DFETCHCONTENT_BASE_DIR=$(LIBRETRO_MELONDSDS_DEPS_DIR) \
	$(foreach d,$(LIBRETRO_MELONDSDS_DEPS),\
		-DFETCHCONTENT_SOURCE_DIR_$(subst -,_,$(call UPPERCASE,$(word 1,$(subst |, ,$(d)))))=$(LIBRETRO_MELONDSDS_DEPS_DIR)/$(word 1,$(subst |, ,$(d)))-src) \
	-DENABLE_OPENGL=OFF \
	-DENABLE_JIT=ON \
	-DENABLE_NETWORKING=ON \
	-DBUILD_SHARED_LIBS=OFF \
	-DCMAKE_POSITION_INDEPENDENT_CODE=ON \
	-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=ON \
	-DCMAKE_C_FLAGS="$(TARGET_CFLAGS) -O2 $(LIBRETRO_MELONDSDS_PGO_FLAGS)" \
	-DCMAKE_CXX_FLAGS="$(TARGET_CXXFLAGS) -O2 $(LIBRETRO_MELONDSDS_PGO_FLAGS)" \
	-DCMAKE_SHARED_LINKER_FLAGS="$(LIBRETRO_MELONDSDS_PGO_FLAGS)"

# (melondsds_libretro.so, the name of the nightly 3 test builds, removed)
define LIBRETRO_MELONDSDS_INSTALL_TARGET_CMDS
	$(call LIBRETRO_NUUBOS_CORE_INSTALL,melonds,melonds_nuubos,$(LIBRETRO_MELONDSDS_BUILDDIR)/src/libretro/melondsds_libretro.so)
	rm -f $(TARGET_DIR)/usr/lib/libretro/melondsds_libretro.so
endef

$(eval $(cmake-package))
