################################################################################
#
# nuubos-themes
#
################################################################################

NUUBOS_THEMES_VERSION = 0.2.0
NUUBOS_THEMES_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-themes/src
NUUBOS_THEMES_SITE_METHOD = local
NUUBOS_THEMES_LICENSE = GPL-3.0+, OFL-1.1 and Apache-2.0 (fonts)
NUUBOS_THEMES_LICENSE_FILES = LICENSE
# The theme compiler (docs/dev/theming.md): on the console for installs,
# on the host to compile the built-in themes into the image (a change to
# the compiler needs host-nuubos-themes-rebuild too).
NUUBOS_THEMES_SUBDIR = compiler
HOST_NUUBOS_THEMES_SUBDIR = compiler
NUUBOS_THEMES_DEPENDENCIES = host-nuubos-themes libcurl libsodium

# Public half of the nuubOS release key: the theme catalogue is signed
# with it, like the update manifests (nuubos-update).
NUUBOS_THEMES_PUBKEY = $(shell tr -d ' \n' < $(BR2_EXTERNAL_NUUBOS_PATH)/board/nuubos/common/ota/update-key.pub 2>/dev/null)

define NUUBOS_THEMES_BUILD_STORE
	$(TARGET_CC) $(TARGET_CFLAGS) $(TARGET_LDFLAGS) \
		-std=c11 -D_GNU_SOURCE -Wall -Wextra -Werror -Wno-format-truncation \
		-DSTORE_PUBKEY_HEX='"$(NUUBOS_THEMES_PUBKEY)"' \
		$(@D)/themestore.c -o $(@D)/nuubos-themestore -lcurl -lsodium
endef
NUUBOS_THEMES_POST_BUILD_HOOKS += NUUBOS_THEMES_BUILD_STORE

NUUBOS_THEMES_SHARE = $(TARGET_DIR)/usr/share/nuubos/themes

define NUUBOS_THEMES_INSTALL_FILES
	$(INSTALL) -D -m 0755 $(@D)/nuubos-themectl $(TARGET_DIR)/usr/bin/nuubos-themectl
	$(INSTALL) -D -m 0755 $(@D)/nuubos-themestore $(TARGET_DIR)/usr/bin/nuubos-themestore
	for t in $$(ls $(@D)/themes); do \
		(cd $(@D)/themes/$$t && find . -type f ! -path './compiled/*' \
			-exec $(INSTALL) -D -m 0644 {} $(NUUBOS_THEMES_SHARE)/$$t/{} \;) || exit 1; \
	done
	# The Theme Studio's font catalogue (theming.md "Fonts"): free fonts
	# (SIL OFL / Apache), copied into a theme when it picks one.
	for f in $$(ls $(@D)/fonts); do \
		$(INSTALL) -D -m 0644 $(@D)/fonts/$$f $(TARGET_DIR)/usr/share/nuubos/fonts/$$f || exit 1; \
	done
	# The default theme of 1.0 was a theme.conf: theme.json replaces it.
	rm -f $(NUUBOS_THEMES_SHARE)/nuubos/theme.conf
	# The default theme first: the others extend it. A failed build keeps
	# the previous compiled folder: the verdict decides, never the files
	# left there.
	for t in nuubos $$(ls $(@D)/themes | grep -vx nuubos); do \
		out="$$($(HOST_DIR)/bin/nuubos-theme-build --themes $(NUUBOS_THEMES_SHARE) \
			--strip $(TARGET_DIR) $(NUUBOS_THEMES_SHARE)/$$t $(NUUBOS_THEMES_SHARE)/$$t/compiled)"; \
		printf '%s\n' "$$out" | grep -v '^OK ' ; \
		printf '%s\n' "$$out" | grep -q '^OK ' || exit 1; \
	done
endef
NUUBOS_THEMES_POST_INSTALL_TARGET_HOOKS += NUUBOS_THEMES_INSTALL_FILES

$(eval $(cargo-package))
$(eval $(host-cargo-package))
