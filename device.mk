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
$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)
$(call inherit-product, frameworks/native/build/phone-xhdpi-4096-dalvik-heap.mk)

# Soong namespaces
PRODUCT_SOONG_NAMESPACES += \
    $(LOCAL_PATH) \
    $(LOCAL_PATH)/configs/init \
    hardware/google/interfaces \
    hardware/google/pixel \
    hardware/google/pixel/power-libperfmgr \
    hardware/google/pixel/thermal \
    hardware/lineage/interfaces/power-libperfmgr

# Shipping API & HIDL
PRODUCT_SHIPPING_API_LEVEL := 29
PRODUCT_HIDL_ENABLED := true

# Dynamic partitions
PRODUCT_USE_DYNAMIC_PARTITIONS := true
AB_OTA_UPDATER := false

# Dalvik / Memory
PRODUCT_ENABLE_UFFD_GC := false

# Init & Fstab
PRODUCT_PACKAGES += \
    fstab.kirin710 \
    fstab.kirin710.vendor_ramdisk \
    fstab.modem \
    fstab.zram2240m \
    ueventd.kirin710.rc \
    init.kirin710.rc \
    init.hisi.rc \
    init.balong_modem.rc \
    init.tee.rc \
    init.connectivity.rc \
    init.connectivity.hi1102a.rc \
    init.audio.rc \
    init.device.rc \
    rild.rc \
    init.hisi.odm.rc \
    init.odm.rc

# HIDL Service Managers & Allocator
PRODUCT_PACKAGES += \
    hwservicemanager \
    vndservicemanager \
    vndservice \
    android.hidl.allocator@1.0-service \
    android.hidl.memory@1.0-impl

# Audio
PRODUCT_PACKAGES += \
    audio.bluetooth.default \
    audio.r_submix.default \
    audio.usb.default \
    android.hardware.bluetooth.audio-impl \
    libaudioclient \
    tinyplay \
    tinycap \
    tinymix \
    tinypcminfo

PRODUCT_COPY_FILES += \
    $(foreach f,a2dp_audio_policy_configuration.xml a2dp_in_audio_policy_configuration.xml audio_effects.xml audio_policy_configuration.xml audio_policy_volumes.xml bluetooth_audio_policy_configuration.xml hearing_aid_audio_policy_configuration.xml r_submix_audio_policy_configuration.xml usb_audio_policy_configuration.xml,\
        $(LOCAL_PATH)/configs/audio/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/$(f)) \
    frameworks/av/services/audiopolicy/config/default_volume_tables.xml:$(TARGET_COPY_OUT_VENDOR)/etc/default_volume_tables.xml

# Bluetooth
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/bluetooth/bt_vendor.conf:$(TARGET_COPY_OUT_VENDOR)/etc/bluetooth/bt_vendor.conf

# Camera
PRODUCT_PACKAGES += \
    Aperture

# DRM & Security (OSS wrappers loading Kirin TEE libs)
PRODUCT_PACKAGES += \
    android.hardware.drm-service.clearkey \
    android.hardware.gatekeeper@1.0-service \
    android.hardware.gatekeeper@1.0-impl \
    android.hardware.keymaster@3.0-service \
    android.hardware.keymaster@3.0-impl

# Fingerprint
PRODUCT_PACKAGES += \
    android.hardware.biometrics.fingerprint-service.ppa

# Health
PRODUCT_PACKAGES += \
    android.hardware.health-service.example \
    vendor.lineage.health-service.default

# Light
PRODUCT_PACKAGES += \
    android.hardware.light-service.lineage

# Media
PRODUCT_COPY_FILES += \
    $(foreach f,media_codecs.xml media_codecs_performance.xml media_profiles_V1_0.xml,\
        $(LOCAL_PATH)/configs/media/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/$(f))

# Memtrack
PRODUCT_PACKAGES += \
    android.hardware.memtrack-service.example

# Power
PRODUCT_PACKAGES += \
    android.hardware.power-service.pixel-libperfmgr

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/powerhint.json:$(TARGET_COPY_OUT_VENDOR)/etc/powerhint.json

# Processgroup / Cgroups
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/task_profiles.json:$(TARGET_COPY_OUT_VENDOR)/etc/task_profiles.json \
    $(LOCAL_PATH)/configs/cgroups.json:$(TARGET_COPY_OUT_VENDOR)/etc/cgroups.json

# Thermal
PRODUCT_PACKAGES += \
    android.hardware.thermal-service.pixel

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/thermal_info_config.json:$(TARGET_COPY_OUT_VENDOR)/etc/thermal_info_config.json

# USB
PRODUCT_PACKAGES += \
    android.hardware.usb-service.basic

# Vibrator
PRODUCT_PACKAGES += \
    android.hardware.vibrator-service.legacy

# Wi-Fi
PRODUCT_PACKAGES += \
    hostapd \
    wpa_supplicant

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/wifi/cfg_ppa_lx2_hisi.ini:$(TARGET_COPY_OUT_VENDOR)/etc/cfg_ppa_lx2_hisi.ini \
    $(LOCAL_PATH)/configs/wifi/cfg_ppa_lx2vb_hisi.ini:$(TARGET_COPY_OUT_VENDOR)/etc/cfg_ppa_lx2vb_hisi.ini \
    $(foreach f,hostapd_hisi.conf p2p_supplicant.conf p2p_supplicant_overlay.conf wpa_supplicant.conf wpa_supplicant_hisi.conf wpa_supplicant_overlay.conf,\
        $(LOCAL_PATH)/configs/wifi/$(f):$(TARGET_COPY_OUT_VENDOR)/etc/wifi/$(f))

# Overlays
PRODUCT_PACKAGES += \
    ApertureOverlay \
    FrameworkResOverlay \
    LineageSDKOverlay \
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

# Vendor properties
PRODUCT_VENDOR_PROPERTIES += \
    ro.sf.lcd_density=480 \
    ro.opengles.version=196610 \
    ro.hwui.use_vulkan=false \
    ro.hardware.egl=mali \
    ro.hardware.vulkan=kirin710 \
    debug.hwui.use_hint_manager=true \
    debug.sf.enable_adpf_cpu_hint=true \
    debug.sf.latch_unsignaled=1 \
    debug.sf.disable_backpressure=1 \
    debug.sf.max_frame_buffer_acquired_buffers=3 \
    ro.surface_flinger.supports_background_blur=0 \
    ro.surface_flinger.has_wide_color_display=false \
    ro.surface_flinger.has_HDR_display=false \
    ro.telephony.default_network=9,9 \
    persist.radio.multisim.config=dsds \
    ro.audio.monitorRotation=true \
    persist.kirin.media.offload.enable=true \
    ro.bt.bdaddr_path=/data/vendor/bluedroid/macbt \
    ro.config.vc_call_vol_steps=15 \
    ro.config.hw_volte_on=true \
    ro.crypto.volume.filenames_mode=aes-256-cts \
    ro.lmk.swap_compression_ratio=3 \
    ro.frp.pst=/dev/block/by-name/frp \
    drm.service.enabled=true

# System_ext / Product properties
PRODUCT_SYSTEM_EXT_PROPERTIES += \
    sys.usb.controller=ff100000.dwc3 \
    sys.usb.configfs=1 \
    persist.sys.radio.huawei=true \
    ro.face.sense_service.camera_id=1
