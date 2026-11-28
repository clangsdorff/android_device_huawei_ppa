#
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

TARGET_FACE_UNLOCK_SUPPORTED := true
TARGET_EXCLUDES_AUDIOFX := true
TARGET_DISABLE_MATLOG := true
TARGET_SUPPORTS_QUICK_TAP := false
TARGET_BOOT_ANIMATION_RES := 1080

# bringup: debuggable userdebug with adb on by default, revert together with permissive selinux
WITH_ADB_INSECURE := true
PRODUCT_SYSTEM_EXT_PROPERTIES += \
    ro.debuggable=1 \
    persist.sys.usb.config=adb
ifneq ($(wildcard device/huawei/ppa/adb_keys.bringup),)
PRODUCT_ADB_KEYS := device/huawei/ppa/adb_keys.bringup
PRODUCT_PACKAGES += adb_keys
endif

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

PRODUCT_GMS_CLIENTID_BASE := android-samsung-ss

PRODUCT_BUILD_PROP_OVERRIDES += \
    BuildDesc="PPAH-L22-user 10.1.1 HUAWEIPPAH-L22 176-CHN-L22 release-keys" \
    BuildFingerprint=HUAWEI/PPAH-L22/HWPPA-H:10/HUAWEIPPAH-L22/10.1.1.176C432:user/release-keys \
    DeviceName=HWPPA-H \
    DeviceProduct=PPAH-L22

# google services are blocked for huawei, user and google apps see a galaxy a16 5g (sm-a166b)
PRODUCT_SYSTEM_EXT_PROPERTIES += \
    ro.spoof.enabled=true \
    ro.spoof.manufacturer=samsung \
    ro.spoof.brand=samsung \
    ro.spoof.model=SM-A166B \
    ro.spoof.device=a16x \
    ro.spoof.product=a16xxx \
    ro.spoof.fingerprint=samsung/a16xxx/a16x:17/CP2A.260605.016/A166BXXUAEZJ5:user/release-keys \
    ro.spoof.release=17
