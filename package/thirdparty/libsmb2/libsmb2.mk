################################################################################
#
# libsmb2
#
################################################################################

LIBSMB2_VERSION = 7.0.0
LIBSMB2_SITE = $(call github,sahlberg,libsmb2,libsmb2-$(LIBSMB2_VERSION))
# The library (lib/, include/) is LGPL-2.1+; libdcerpc (since 7.0), the
# examples and the utilities (BSD-2-Clause) are not built: the share list
# (smb2_share_enum_async) is in libsmb2 itself.
LIBSMB2_LICENSE = LGPL-2.1+
LIBSMB2_LICENSE_FILES = COPYING LICENCE-LGPL-2.1.txt
LIBSMB2_INSTALL_STAGING = YES
# NTLM only: no Kerberos/GSSAPI (libkrb5 is in the image for Steam Link,
# but share listing never needs it).
LIBSMB2_CONF_OPTS = \
	-DBUILD_SHARED_LIBS=ON \
	-DENABLE_EXAMPLES=OFF \
	-DENABLE_UTILS=OFF \
	-DENABLE_LIBDCERPC=OFF \
	-DENABLE_LIBQUIC=OFF \
	-DENABLE_RDMA=OFF \
	-DENABLE_LIBKRB5=OFF \
	-DENABLE_GSSAPI=OFF

$(eval $(cmake-package))
