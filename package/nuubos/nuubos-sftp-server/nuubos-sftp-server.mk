################################################################################
# nuubos-sftp-server
################################################################################

NUUBOS_SFTP_SERVER_VERSION = 0.1.0
NUUBOS_SFTP_SERVER_SITE = $(BR2_EXTERNAL_NUUBOS_PATH)/package/nuubos/nuubos-sftp-server/src
NUUBOS_SFTP_SERVER_SITE_METHOD = local
NUUBOS_SFTP_SERVER_LICENSE = GPL-3.0+
NUUBOS_SFTP_SERVER_LICENSE_FILES = LICENSE
NUUBOS_SFTP_SERVER_DEPENDENCIES = openssh

# OpenSSH's Buildroot package builds the subsystem helper even when its
# client/server install options are disabled. Install only that helper so
# Dropbear remains the sole SSH daemon on nuubOS. Dropbear runs the
# wrapper, which starts sessions in /userdata.
define NUUBOS_SFTP_SERVER_BUILD_CMDS
	test -x $(OPENSSH_DIR)/sftp-server
endef

define NUUBOS_SFTP_SERVER_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(OPENSSH_DIR)/sftp-server $(TARGET_DIR)/usr/libexec/sftp-server.bin
	$(INSTALL) -D -m 0755 $(@D)/sftp-server $(TARGET_DIR)/usr/libexec/sftp-server
endef

# OpenSSH always installs its /etc/ssh configs: removed at finalize, so a
# later reinstall of openssh (e.g. a version bump) cannot bring them back.
define NUUBOS_SFTP_SERVER_REMOVE_SSH_CONFIG
	$(RM) -rf $(TARGET_DIR)/etc/ssh
endef
NUUBOS_SFTP_SERVER_TARGET_FINALIZE_HOOKS += NUUBOS_SFTP_SERVER_REMOVE_SSH_CONFIG

$(eval $(generic-package))
