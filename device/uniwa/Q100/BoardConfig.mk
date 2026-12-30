#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/uniwa/Q100

# Inherit from upstream xelex mt6789-common
include device/xelex/mt6789-common/BoardConfigCommon.mk

# Bootloader
TARGET_BOOTLOADER_BOARD_NAME := g2621tmc_v1_ga_ld_q100_t

# Density
TARGET_SCREEN_DENSITY := 192
TARGET_RECOVERY_DENSITY := hdpi

# DTBO & DTB (MediaTek LK2 requires mkdtboimg table header with page_size=2048; dtb.img must have no trailing padding)
BOARD_DTB_CFG := $(DEVICE_PATH)/kernel/dtb.cfg
BOARD_CUSTOM_DTBIMG_MK := $(DEVICE_PATH)/kernel/dtb.mk
BOARD_DTBO_CFG := $(DEVICE_PATH)/kernel/dtbo.cfg
BOARD_RAMDISK_USE_LZ4 := true

# HIDL (Q100 DSDS slot1/slot2 & SIM1/SIM2 delta)
DEVICE_MANIFEST_FILE += $(DEVICE_PATH)/manifest.xml

# Kernel
TARGET_KERNEL_CONFIG += q100.config

# Kernel Modules
BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/kernel/modules.load.ramdisk))
BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/kernel/modules.load.recovery))
BOARD_VENDOR_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/kernel/modules.load))
BOOT_KERNEL_MODULES := $(BOARD_VENDOR_RAMDISK_RECOVERY_KERNEL_MODULES_LOAD) $(BOARD_VENDOR_RAMDISK_KERNEL_MODULES_LOAD)

# Properties (Q100 delta)
TARGET_VENDOR_PROP += $(DEVICE_PATH)/vendor.prop

# SEPolicy (Q100 delta)
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor

# Verified Boot: keep AVB verification active (--flags 1, HASHTREE_DISABLED only)
# so MediaTek LK passes vbmeta digest/device_state/SPL Root of Trust to TrustKernel KeyMint.
ifneq ($(WITH_AVB),true)
BOARD_AVB_MAKE_VBMETA_IMAGE_ARGS := $(filter-out --flags 3,$(BOARD_AVB_MAKE_VBMETA_IMAGE_ARGS)) --flags 1
endif

# SPL (matching stock Q100 vendor)
BOOT_SECURITY_PATCH := 2025-12-05
VENDOR_SECURITY_PATCH := $(BOOT_SECURITY_PATCH)

# Inherit proprietary vendor rules
include vendor/uniwa/Q100/BoardConfigVendor.mk
