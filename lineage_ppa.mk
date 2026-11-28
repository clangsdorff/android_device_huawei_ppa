#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

TARGET_FACE_UNLOCK_SUPPORTED := true
TARGET_EXCLUDES_AUDIOFX := true
TARGET_DISABLE_MATLOG := true
TARGET_SUPPORTS_QUICK_TAP := false
TARGET_BOOT_ANIMATION_RES := 1080

$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)
$(call inherit-product, vendor/lineage/config/common_full_phone.mk)
$(call inherit-product, device/huawei/ppa/device.mk)
$(call inherit-product-if-exists, vendor/gapps/arm64/arm64-vendor.mk)

PRODUCT_NAME := lineage_ppa
PRODUCT_DEVICE := ppa
PRODUCT_BRAND := HUAWEI
PRODUCT_MODEL := PPA-LX2
PRODUCT_MANUFACTURER := HUAWEI

PRODUCT_GMS_CLIENTID_BASE := android-huawei

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildDesc="PPAH-L22-user 10.1.1 HUAWEIPPAH-L22 176-CHN-L22 release-keys" \
    BuildFingerprint=HUAWEI/PPAH-L22/HWPPA-H:10/HUAWEIPPAH-L22/10.1.1.176C432:user/release-keys \
    DeviceName=HWPPA-H \
    DeviceProduct=PPAH-L22
