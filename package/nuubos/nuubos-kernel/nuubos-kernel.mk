################################################################################
#
# nuubOS Linux integration
#
################################################################################

# Panels with a firmware file are the H700's (board/nuubos/platform/<name>).
NUUBOS_KERNEL_PANELS = $(BR2_EXTERNAL_NUUBOS_PATH)/board/nuubos/platform/$(notdir $(call qstrip,$(BR2_LINUX_KERNEL_PATCH)))/panel-firmware/presets

define NUUBOS_LINUX_GENERATE_PANEL_FIRMWARE
	rm -rf $(LINUX_DIR)/firmware/panels
	mkdir -p $(LINUX_DIR)/firmware/panels
	$(BR2_EXTERNAL_NUUBOS_PATH)/scripts/generate-panel-firmware.py \
		--presets $(NUUBOS_KERNEL_PANELS) \
		--output $(LINUX_DIR)/firmware/panels
endef

ifneq ($(wildcard $(NUUBOS_KERNEL_PANELS)),)
LINUX_POST_PATCH_HOOKS += NUUBOS_LINUX_GENERATE_PANEL_FIRMWARE
endif
