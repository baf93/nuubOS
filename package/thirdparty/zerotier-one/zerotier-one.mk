################################################################################
#
# zerotier-one
#
################################################################################

ZEROTIER_ONE_VERSION = 1.16.2
# The tag explicitly: ZeroTierOne also has a branch named like each release,
# and the generic archive URL answers "multiple possibilities" (105 bytes).
ZEROTIER_ONE_SITE = https://github.com/zerotier/ZeroTierOne/archive/refs/tags
ZEROTIER_ONE_SOURCE = $(ZEROTIER_ONE_VERSION).tar.gz
# The client (node/, osdep/, service/, one.cpp) is MPL-2.0; nonfree/ (the
# network controller, source-available) is never built (no ZT_NONFREE).
# Bundled and built in: miniupnpc + libnatpmp (BSD-3-Clause), http-parser
# and nlohmann/json (MIT).
ZEROTIER_ONE_LICENSE = MPL-2.0, BSD-3-Clause (miniupnpc, libnatpmp), MIT (http-parser, nlohmann-json)
ZEROTIER_ONE_LICENSE_FILES = LICENSE.txt LICENSE-MPL.txt ext/miniupnpc/LICENSE \
	ext/libnatpmp/LICENSE ext/http-parser/LICENSE-MIT ext/nlohmann/LICENSE.MIT

# ZT_SSO_SUPPORTED=0: no Rust "zeroidc" (OIDC sign-in to networks); only
# the zerotier-one daemon (zerotier-cli/idtool are links to it, not
# needed: nuubos-ztd uses the local API).
define ZEROTIER_ONE_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) -f make-linux.mk \
		CC="$(TARGET_CC)" CXX="$(TARGET_CXX)" \
		CFLAGS="$(TARGET_CFLAGS) -O2" CXXFLAGS="$(TARGET_CXXFLAGS) -O2" \
		LDFLAGS="$(TARGET_LDFLAGS) -pie -Wl,-z,relro,-z,now" \
		ZT_SSO_SUPPORTED=0 zerotier-one
endef

define ZEROTIER_ONE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/zerotier-one $(TARGET_DIR)/usr/sbin/zerotier-one
endef

$(eval $(generic-package))
