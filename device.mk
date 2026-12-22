#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

LOCAL_PATH := device/huawei/ppa

# Proprietary vendor blobs
$(call inherit-product-if-exists, vendor/huawei/ppa/ppa-vendor.mk)

# Common product configurations
$(call inherit-product, $(SRC_TARGET_DIR)/product/non_ab_device.mk)
$(call inherit-product, frameworks/native/build/phone-xhdpi-4096-dalvik-heap.mk)

# API levels
PRODUCT_SHIPPING_API_LEVEL := 29

# Dexpreopt (dex2oat keeps the last --compiler-filter, the profile still picks image classes)
PRODUCT_DEX_PREOPT_BOOT_FLAGS += --compiler-filter=speed
PRODUCT_SYSTEM_SERVER_COMPILER_FILTER := speed

# Partitions
PRODUCT_USE_DYNAMIC_PARTITIONS := true
AB_OTA_UPDATER := false

# Emulated storage (emulated_storage.mk without sdcardfs.enabled=0, the kernel has no fuse bpf)
PRODUCT_QUOTA_PROJID := 1
PRODUCT_FS_CASEFOLD := 1
PRODUCT_VENDOR_PROPERTIES += \
    external_storage.casefold.enabled=1 \
    external_storage.projid.enabled=1

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/configs/init \
    hardware/google/interfaces \
    hardware/google/pixel \
    hardware/google/pixel/power-libperfmgr \
    hardware/google/pixel/pixelstats \
    hardware/google/pixel/thermal \
    hardware/lineage/interfaces/power-libperfmgr

# Audio
PRODUCT_PACKAGES += \
    android.hardware.audio.service.ppa \
    android.hardware.audio@6.0-impl \
    android.hardware.audio.effect@6.0-impl \
    android.hardware.bluetooth.audio-impl \
    audio.bluetooth.default \
    audio.primary.ppa \
    audio.r_submix.default \
    audio.usb.default

PRODUCT_PACKAGES_DEBUG += \
    tinycap \
    tinymix \
    tinypcminfo \
    tinyplay

PRODUCT_COPY_FILES += \
    $(foreach f,audio_effects.xml audio_policy_configuration.xml audio_policy_volumes.xml bluetooth_audio_policy_configuration.xml r_submix_audio_policy_configuration.xml usb_audio_policy_configuration.xml,\
        $(LOCAL_PATH)/configs/audio/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/$(f)) \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml

# Bluetooth
PRODUCT_PACKAGES += \
    android.hardware.bluetooth-service.ppa

# Camera
PRODUCT_PACKAGES += \
    Aperture \
    libshim_hwcam_looper

# DRM
PRODUCT_PACKAGES += \
    android.hardware.drm-service.clearkey

# Fingerprint
PRODUCT_PACKAGES += \
    android.hardware.biometrics.fingerprint-service.ppa

# Gatekeeper & Keymaster (stock prebuilt blobs)
PRODUCT_PACKAGES += \
    android.hardware.gatekeeper@1.0-impl \
    android.hardware.gatekeeper@1.0-service \
    android.hardware.gatekeeper@1.0-service.ppa.rc \
    android.hardware.keymaster@3.0-impl \
    android.hardware.keymaster@3.0-service \
    android.hardware.keymaster@3.0-service.ppa.rc

# Graphics (aosp gralloc1 passthrough and composer 2.2)
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator@2.0-impl \
    android.hardware.graphics.allocator@2.0-service \
    android.hardware.graphics.allocator@2.0-service.ppa.rc \
    android.hardware.graphics.composer@2.2-service \
    android.hardware.graphics.composer@2.2-service.ppa.rc \
    android.hardware.graphics.mapper@2.0-impl.ppa

# Health
PRODUCT_PACKAGES += \
    android.hardware.health-service.example

# HIDL
PRODUCT_HIDL_ENABLED := true

PRODUCT_PACKAGES += \
    android.hidl.allocator@1.0-service \
    android.hidl.memory@1.0-impl \
    hwservicemanager \
    vndservice \
    vndservicemanager

# IMS
$(call inherit-product, hardware/lineage/generic-ims/ims.mk)

PRODUCT_PACKAGES += \
    libshim_balong_pcscf

# Init
PRODUCT_PACKAGES += \
    fstab.kirin710 \
    fstab.kirin710.vendor_ramdisk \
    fstab.modem \
    fstab.zram1536m \
    init.audio.rc \
    init.balong_modem.rc \
    init.connectivity.hi1102a.rc \
    init.connectivity.rc \
    init.device.rc \
    init.hisi.odm.rc \
    init.hisi.rc \
    init.hisi.usb.rc \
    init.kirin710.rc \
    init.tee.rc \
    rild.rc \
    ueventd.kirin710.rc

PRODUCT_PACKAGES_DEBUG += \
    ppa_dfxlog.rc \
    ppa_dfxlog.sh

# Mountpoints the stock init and blobs expect
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/modem_log/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/sec_storage/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/splash2/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_VENDOR)/modem/modem_fw/.keep

# Keylayout
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/idc/huawei_ts_kit.idc:$(TARGET_COPY_OUT_VENDOR)/usr/idc/huawei_ts_kit.idc \
    $(LOCAL_PATH)/configs/keylayout/huawei_ts_kit.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/huawei_ts_kit.kl

# Light
PRODUCT_PACKAGES += \
    android.hardware.light-service.lineage

# Media
PRODUCT_PACKAGES += \
    android.hardware.media.omx@1.0-service.ppa \
    libstagefrighthw.ppa

PRODUCT_COPY_FILES += \
    $(foreach f,media_codecs.xml media_codecs_performance.xml media_profiles_V1_0.xml,\
        $(LOCAL_PATH)/configs/media/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/$(f))

# Memtrack
PRODUCT_PACKAGES += \
    android.hardware.memtrack-service.example

# Overlays
PRODUCT_PACKAGES += \
    ApertureOverlay \
    FrameworkResOverlay \
    LauncherOverlay \
    SettingsProviderOverlay \
    SettingsOverlay \
    SystemUIOverlay \
    TelephonyOverlay \
    WifiOverlay

# Permissions
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.audio.low_latency.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.audio.low_latency.xml \
    frameworks/native/data/etc/android.hardware.bluetooth.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth.xml \
    frameworks/native/data/etc/android.hardware.bluetooth_le.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.bluetooth_le.xml \
    frameworks/native/data/etc/android.hardware.camera.autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.flash-autofocus.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.flash-autofocus.xml \
    frameworks/native/data/etc/android.hardware.camera.front.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.front.xml \
    frameworks/native/data/etc/android.hardware.camera.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.xml \
    frameworks/native/data/etc/android.hardware.ethernet.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.ethernet.xml \
    frameworks/native/data/etc/android.hardware.fingerprint.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.fingerprint.xml \
    frameworks/native/data/etc/android.hardware.location.gps.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.location.gps.xml \
    frameworks/native/data/etc/android.hardware.opengles.aep.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.opengles.aep.xml \
    frameworks/native/data/etc/android.hardware.sensor.accelerometer.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.accelerometer.xml \
    frameworks/native/data/etc/android.hardware.sensor.compass.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.compass.xml \
    frameworks/native/data/etc/android.hardware.sensor.light.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.light.xml \
    frameworks/native/data/etc/android.hardware.sensor.proximity.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.sensor.proximity.xml \
    frameworks/native/data/etc/android.hardware.telephony.gsm.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.gsm.xml \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.hardware.usb.accessory.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.accessory.xml \
    frameworks/native/data/etc/android.hardware.usb.host.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.usb.host.xml \
    frameworks/native/data/etc/android.hardware.vulkan.compute-0.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.compute.xml \
    frameworks/native/data/etc/android.hardware.vulkan.level-1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.level.xml \
    frameworks/native/data/etc/android.hardware.vulkan.version-1_1.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.vulkan.version.xml \
    frameworks/native/data/etc/android.hardware.wifi.direct.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.direct.xml \
    frameworks/native/data/etc/android.hardware.wifi.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.wifi.xml \
    frameworks/native/data/etc/handheld_core_hardware.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/handheld_core_hardware.xml

# Power
PRODUCT_PACKAGES += \
    android.hardware.power-service.pixel-libperfmgr

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/power/powerhint.json:$(TARGET_COPY_OUT_VENDOR)/etc/powerhint.json

# Processgroup
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/processgroup/cgroups.json:$(TARGET_COPY_OUT_VENDOR)/etc/cgroups.json \
    $(LOCAL_PATH)/configs/processgroup/task_profiles.json:$(TARGET_COPY_OUT_VENDOR)/etc/task_profiles.json

# Radio
PRODUCT_PACKAGES += \
    android.hardware.radio-service.ppa

# Sensors
PRODUCT_PACKAGES += \
    android.hardware.sensors@1.0-service.ppa

# Thermal
PRODUCT_PACKAGES += \
    android.hardware.thermal-service.pixel \
    pixelatoms-cpp

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/thermal/thermal_info_config.json:$(TARGET_COPY_OUT_VENDOR)/etc/thermal_info_config.json

# USB
PRODUCT_PACKAGES += \
    android.hardware.usb-service.basic

# Vibrator
PRODUCT_PACKAGES += \
    android.hardware.vibrator-service.legacy

# Wi-Fi
PRODUCT_PACKAGES += \
    android.hardware.wifi-service \
    android.hardware.wifi.supplicant@1.2.vendor \
    hostapd \
    libwifi-hal-hisi \
    wifi_vendor_hal_hisi.xml

PRODUCT_COPY_FILES += \
    $(foreach f,cfg_ppa_lx2_hisi.ini cfg_ppa_lx2vb_hisi.ini,\
        $(LOCAL_PATH)/configs/wifi/cfg_ppa_lx2_hisi.ini:$(TARGET_COPY_OUT_VENDOR)/etc/$(f)) \
    $(foreach f,p2p_supplicant.conf p2p_supplicant_hisi.conf p2p_supplicant_overlay.conf wpa_supplicant.conf wpa_supplicant_hisi.conf wpa_supplicant_overlay.conf,\
        $(LOCAL_PATH)/configs/wifi/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/wifi/$(f))
