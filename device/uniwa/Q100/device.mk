#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Override mt6789-common mtk-kpd.kl (first PRODUCT_COPY_FILES entry wins)
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/keylayout/mtk-kpd.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/mtk-kpd.kl

# Inherit from upstream xelex mt6789-common
$(call inherit-product, device/xelex/mt6789-common/common.mk)

# AAPT & Boot animation
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := hdpi
TARGET_SCREEN_WIDTH := 720
TARGET_SCREEN_HEIGHT := 672

# Init (Q100 delta, auto-loaded from /vendor/etc/init/ and recovery /system/etc/init/)
PRODUCT_PACKAGES += \
    init.Q100.rc \
    init.recovery.Q100.rc

# Physical QWERTY Keypad, Touchpad, Display, GNSS & Q100 feature overrides
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/display/display_id_0.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/displayconfig/display_id_0.xml \
    $(LOCAL_PATH)/configs/display/display_settings.xml:$(TARGET_COPY_OUT_PRODUCT)/etc/display_settings.xml \
    $(LOCAL_PATH)/configs/gps/gps.conf:$(TARGET_COPY_OUT_VENDOR)/etc/gps.conf \
    $(LOCAL_PATH)/configs/idc/aw9523b-key.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/aw9523b-key.idc \
    $(LOCAL_PATH)/configs/idc/hyn2_ts_pad.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/hyn2_ts_pad.idc \
    $(LOCAL_PATH)/configs/keychars/aw9523b-key.kcm:$(TARGET_COPY_OUT_VENDOR)/usr/keychars/aw9523b-key.kcm \
    $(LOCAL_PATH)/configs/keylayout/aw9523b-key.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/aw9523b-key.kl \
    $(LOCAL_PATH)/configs/keylayout/soc_odm_custom-key.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/soc_odm_custom-key.kl \
    $(LOCAL_PATH)/configs/permissions/unavailable_features_q100.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/unavailable_features_q100.xml

# Overlays, KeyboardLayout, Tile App & Shims
PRODUCT_PACKAGES += \
    CarrierConfigOverlayQ100 \
    FrameworksResOverlayQ100 \
    LineageSDKOverlayQ100 \
    SystemUIOverlayQ100 \
    Q100KeyboardLayout \
    Q100ScreenMode \
    libkeymint_shim

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH)

# Inherit proprietary vendor files
$(call inherit-product, vendor/uniwa/Q100/Q100-vendor.mk)
