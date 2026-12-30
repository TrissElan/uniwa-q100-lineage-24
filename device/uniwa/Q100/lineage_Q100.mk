#
# SPDX-License-Identifier: Apache-2.0
#

$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)

$(call inherit-product, device/uniwa/Q100/device.mk)
$(call inherit-product, vendor/lineage/config/common_full_phone.mk)

PRODUCT_NAME := lineage_Q100
PRODUCT_DEVICE := Q100
PRODUCT_MANUFACTURER := UNIWA
PRODUCT_BRAND := UNIWA
PRODUCT_MODEL := Q100

PRODUCT_GMS_CLIENTID_BASE := android-uniwa

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildFingerprint=UNIWA/Q100/Q100:13/TP1A.220624.014/20261125:user/release-keys \
    DeviceProduct=Q100
