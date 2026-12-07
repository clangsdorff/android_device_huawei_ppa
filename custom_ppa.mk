#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

TARGET_FACE_UNLOCK_SUPPORTED := true
TARGET_EXCLUDES_AUDIOFX := true
TARGET_DISABLE_MATLOG := true
TARGET_SUPPORTS_QUICK_TAP := false
TARGET_BOOT_ANIMATION_RES := 1080
TARGET_SCREEN_WIDTH := 1080
TARGET_SCREEN_HEIGHT := 2400

$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)
$(call inherit-product, vendor/custom/config/common_full_phone.mk)
$(call inherit-product, device/huawei/ppa/device.mk)

PRODUCT_NAME := custom_ppa
PRODUCT_DEVICE := ppa
PRODUCT_BRAND := HUAWEI
PRODUCT_MODEL := PPA-LX2
PRODUCT_MANUFACTURER := HUAWEI

PRODUCT_GMS_CLIENTID_BASE := android-samsung-ss

PRODUCT_SYSTEM_BRAND := samsung
PRODUCT_SYSTEM_DEVICE := a16
PRODUCT_SYSTEM_MANUFACTURER := samsung
PRODUCT_SYSTEM_MODEL := SM-A165F
PRODUCT_SYSTEM_NAME := a16nsxx

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildDesc="a16nsxx-user 17 CP2A.260605.016 A165FXXUBEZJ7 release-keys" \
    BuildFingerprint=samsung/a16nsxx/a16:17/CP2A.260605.016/A165FXXUBEZJ7:user/release-keys \
    BuildSystemFingerprint=samsung/a16nsxx/a16:17/CP2A.260605.016/A165FXXUBEZJ7:user/release-keys \
    DeviceName=HWPPA-H \
    DeviceProduct=PPAH-L22

# PRODUCT_SHIPPING_API_LEVEL < 30 without BOARD_USES_PRODUCTIMAGE skips common
# product props in gen_build_prop.py, so setting them here overrides system/system_ext
# at early init while keeping vendor and odm as huawei
PRODUCT_PRODUCT_PROPERTIES += \
    ro.product.property_source_order=product,system,system_ext,odm,vendor \
    ro.product.product.brand=samsung \
    ro.product.product.device=a16 \
    ro.product.product.manufacturer=samsung \
    ro.product.product.model=SM-A165F \
    ro.product.product.name=a16nsxx \
    ro.product.build.fingerprint=samsung/a16nsxx/a16:17/CP2A.260605.016/A165FXXUBEZJ7:user/release-keys \
    ro.product.system.device=a16 \
    ro.product.system.name=a16nsxx \
    ro.product.system_ext.brand=samsung \
    ro.product.system_ext.device=a16 \
    ro.product.system_ext.manufacturer=samsung \
    ro.product.system_ext.model=SM-A165F \
    ro.product.system_ext.name=a16nsxx

PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.build.fingerprint=HUAWEI/PPAH-L22/HWPPA-H:10/HUAWEIPPAH-L22/10.1.1.176C432:user/release-keys

PRODUCT_ODM_PROPERTIES += \
    ro.odm.build.fingerprint=HUAWEI/PPAH-L22/HWPPA-H:10/HUAWEIPPAH-L22/10.1.1.176C432:user/release-keys

# Release config, outside release/ so other products in the tree do not load it
PRODUCT_RELEASE_CONFIG_MAPS += device/huawei/ppa/release_config/release_config_map.textproto
