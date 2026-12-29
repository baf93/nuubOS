################################################################################
#
# nuubui-home
#
################################################################################

NUUBUI_HOME_VERSION = 0.1.0
NUUBUI_HOME_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubui-home/src
NUUBUI_HOME_SITE_METHOD = local
NUUBUI_HOME_LICENSE = GPL-3.0-only, CC-BY-4.0
NUUBUI_HOME_LICENSE_FILES = LICENSE ui/assets/icons/LICENSE.txt ui/assets/icons/ATTRIBUTION.txt

# Slint crates with the nuubOS patches (patches/packages/<crate>), used
# through [patch.crates-io] in Cargo.toml: the pristine crates come from the
# offline cargo cache.
NUUBUI_HOME_SLINT_CRATES = i-slint-core i-slint-renderer-software
define NUUBUI_HOME_VENDOR_SLINT
	$(foreach c,$(NUUBUI_HOME_SLINT_CRATES),
		test -f $(DL_DIR)/br-cargo-home/registry/cache/*/$(c)-1.18.1.crate
		rm -rf $(@D)/vendor/$(c)
		mkdir -p $(@D)/vendor/$(c)
		tar -xzf $(DL_DIR)/br-cargo-home/registry/cache/*/$(c)-1.18.1.crate -C $(@D)/vendor/$(c) --strip-components=1
		$(APPLY_PATCHES) $(@D)/vendor/$(c) $(BR2_EXTERNAL_NUUBOS_PATH)/patches/packages/$(c) \*.patch
	)
endef
NUUBUI_HOME_POST_RSYNC_HOOKS += NUUBUI_HOME_VENDOR_SLINT

# The Quick Menu's source, part of nuubUI without labwc (Cargo.toml has it
# beside this package, as in package/nuubos).
define NUUBUI_HOME_COPY_QUICK_MENU
	rsync -a --delete $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-quick-menu/src/ $(@D)/quick-menu/
	$(SED) 's#path = "../nuubos-quick-menu"#path = "quick-menu"#' $(@D)/Cargo.toml
endef
NUUBUI_HOME_POST_RSYNC_HOOKS += NUUBUI_HOME_COPY_QUICK_MENU

# csrc/ (the small compositor); mesa3d for its headers only, on a console
# with a 3D GPU.
NUUBUI_HOME_DEPENDENCIES += host-python3 libdrm libxkbcommon wayland \
	$(if $(BR2_PACKAGE_MESA3D),mesa3d)
define NUUBUI_HOME_INSTALL_NOTICES
	$(call NUUBOS_CARGO_NOTICES,nuubui-home,$(@D))
endef
NUUBUI_HOME_POST_INSTALL_TARGET_HOOKS += NUUBUI_HOME_INSTALL_NOTICES

# Cargo.toml's release profile (LTO, one codegen unit) is what we ship:
# Buildroot exports CARGO_PROFILE_RELEASE_LTO=false and CODEGEN_UNITS=16,
# and the environment beats Cargo.toml. The binary is read from the card
# at every boot (docs/dev/platform.md "Boot time").
# The symbols stay in the build directory (Buildroot strips the installed
# program): tools/fntrace needs them, and so does reading a crash.
# order.ld: the functions of the first picture beside each other, in the
# order they are called (docs/dev/minimal-stack.md "The link order").
NUUBUI_HOME_CARGO_ENV = \
	CARGO_PROFILE_RELEASE_LTO="true" \
	CARGO_PROFILE_RELEASE_CODEGEN_UNITS="1" \
	CARGO_PROFILE_RELEASE_STRIP="none" \
	CARGO_TARGET_$(call UPPERCASE,$(RUSTC_TARGET_NAME))_RUSTFLAGS="-Clink-arg=-Wl,-z,pack-relative-relocs -Clink-arg=-Wl,--section-ordering-file=$(@D)/order.ld"

$(eval $(cargo-package))
