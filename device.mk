#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

LOCAL_PATH := device/huawei/ppa

# Proprietary vendor blobs
$(call inherit-product-if-exists, vendor/huawei/ppa/ppa-vendor.mk)

# IMS
$(call inherit-product, hardware/lineage/generic-ims/ims.mk)

PRODUCT_PACKAGES += \
    libshim_balong_pcscf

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
    hardware/google/pixel/pixelstats \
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
OVERRIDE_ENABLE_UFFD_GC := false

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
    init.hisi.usb.rc \
    android.hardware.keymaster@3.0-service.ppa.rc \
    android.hardware.gatekeeper@1.0-service.ppa.rc \
    android.hardware.graphics.allocator@2.0-service.ppa.rc \
    android.hardware.graphics.composer@2.2-service \
    android.hardware.graphics.composer@2.2-service.ppa.rc

PRODUCT_PACKAGES_DEBUG += \
    ppa_dfxlog.rc \
    ppa_dfxlog.sh

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/sec_storage/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/splash2/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_ROOT)/modem_log/.keep \
    $(LOCAL_PATH)/configs/init/.keep:$(TARGET_COPY_OUT_VENDOR)/modem/modem_fw/.keep

# HIDL Service Managers & Allocator
PRODUCT_PACKAGES += \
    hwservicemanager \
    vndservicemanager \
    vndservice \
    android.hidl.allocator@1.0-service \
    android.hidl.memory@1.0-impl

# Graphics (aosp gralloc0 passthrough)
PRODUCT_PACKAGES += \
    android.hardware.graphics.allocator@2.0-impl \
    android.hardware.graphics.allocator@2.0-service \
    android.hardware.graphics.mapper@2.0-impl-2.1

# Soundtrigger (aosp passthrough impl, 64-bit audioserver)
PRODUCT_PACKAGES += \
    android.hardware.soundtrigger@2.0-impl

# Audio
PRODUCT_PACKAGES += \
    audio.bluetooth.default \
    audio.primary.default \
    audio.r_submix.default \
    audio.usb.default \
    android.hardware.audio@5.0-impl \
    android.hardware.audio.effect@5.0-impl \
    android.hardware.bluetooth.audio-impl \
    vendor.huawei.hardware.audio@5.0-service \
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
    Aperture \
    libshim_hwcam_looper

# DRM & Security (stock tee clients, aosp passthrough impls)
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
PRODUCT_PACKAGES += \
    android.hardware.media.omx@1.0-service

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

# Keylayout
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/keylayout/huawei_ts_kit.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/huawei_ts_kit.kl

# Processgroup / Cgroups
PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/task_profiles.json:$(TARGET_COPY_OUT_VENDOR)/etc/task_profiles.json \
    $(LOCAL_PATH)/configs/cgroups.json:$(TARGET_COPY_OUT_VENDOR)/etc/cgroups.json

# Thermal
PRODUCT_PACKAGES += \
    android.hardware.thermal-service.pixel \
    pixelatoms-cpp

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
    hostapd

PRODUCT_COPY_FILES += \
    $(LOCAL_PATH)/configs/wifi/cfg_ppa_lx2_hisi.ini:$(TARGET_COPY_OUT_VENDOR)/etc/cfg_ppa_lx2_hisi.ini \
    $(LOCAL_PATH)/configs/wifi/cfg_ppa_lx2vb_hisi.ini:$(TARGET_COPY_OUT_VENDOR)/etc/cfg_ppa_lx2vb_hisi.ini \
    $(foreach f,hostapd_hisi.conf p2p_supplicant.conf p2p_supplicant_hisi.conf p2p_supplicant_overlay.conf wpa_supplicant.conf wpa_supplicant_hisi.conf wpa_supplicant_overlay.conf,\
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
    ro.sf.lcd_density=420 \
    ro.opengles.version=196610 \
    ro.hwui.use_vulkan=false \
    ro.hardware.egl=mali \
    ro.hardware.vulkan=kirin710 \
    debug.hwui.use_hint_manager=false \
    debug.sf.enable_adpf_cpu_hint=false \
    debug.sf.auto_latch_unsignaled=true \
    debug.sf.enable_gl_backpressure=1 \
    debug.sf.use_phase_offsets_as_durations=1 \
    debug.sf.late.sf.duration=6100000 \
    debug.sf.late.app.duration=10500000 \
    debug.sf.early.sf.duration=10500000 \
    debug.sf.early.app.duration=10500000 \
    debug.sf.earlyGl.sf.duration=10500000 \
    debug.sf.earlyGl.app.duration=10500000 \
    ro.surface_flinger.max_frame_buffer_acquired_buffers=3 \
    ro.surface_flinger.running_without_sync_framework=false \
    ro.surface_flinger.use_color_management=false \
    ro.surface_flinger.enable_frame_rate_override=false \
    ro.surface_flinger.use_content_detection_for_refresh_rate=false \
    ro.surface_flinger.supports_background_blur=0 \
    ro.surface_flinger.has_wide_color_display=false \
    ro.surface_flinger.has_HDR_display=false \
    ro.telephony.default_network=9,9 \
    persist.radio.multisim.config=dsds \
    ro.audio.monitorRotation=true \
    persist.kirin.media.offload.enable=true \
    ro.bt.bdaddr_path=/data/vendor/bluedroid/macbt \
    ro.config.vc_call_vol_steps=15 \
    ro.crypto.volume.filenames_mode=aes-256-cts \
    ro.lmk.use_psi=true \
    ro.lmk.psi_partial_stall_ms=70 \
    ro.lmk.psi_complete_stall_ms=700 \
    ro.lmk.thrashing_limit=100 \
    ro.lmk.thrashing_limit_decay=25 \
    ro.lmk.swap_free_low_percentage=20 \
    ro.lmk.swap_compression_ratio=3 \
    ro.lmk.kill_heaviest_task=true \
    ro.lmk.kill_timeout_ms=100 \
    ro.frp.pst=/dev/block/by-name/frp \
    drm.service.enabled=true

# Radio (stock odm/phone.prop section 0X38521000, loaded by huawei init on emui)
PRODUCT_VENDOR_PROPERTIES += \
    vendor.rild.libpath=/vendor/lib64/libbalong-ril.so \
    odm.rild.libpath1=/vendor/lib64/libbalong-ril-1.so \
    odm.rild.libpath=/vendor/lib64/libbalong-ril.so \
    odm.rild.rild1_ready_to_start=false \
    persist.odm.diffcell_plmn_srch_timer=1200 \
    persist.odm.dsds.enabled=true \
    persist.odm.maxfailnum_plmn_srch_timer=86400 \
    persist.odm.radio.c_roam=true \
    persist.odm.radio.nv_by_card=2 \
    persist.odm.radio.overseas=true \
    persist.odm.radio.test_card_nv=false \
    persist.odm.samecell_plmn_srch_timer=2400 \
    persist.odm.support_lte_modem1=true \
    ro.odm.config.client_number=5 \
    ro.odm.config.def_commril=ALL_MODE \
    ro.odm.config.hw_dsda=false \
    ro.odm.config.hw_ipv6_support=true \
    ro.odm.config.hw_save_pin=true \
    ro.odm.config.is_start_commril=true \
    ro.odm.config.m1csimlteflwims=true \
    ro.odm.config.modem_number=2 \
    ro.odm.config.rep_cell_list=true \
    ro.odm.config.sup_six_at_chan=true \
    ro.odm.config.support_crrconn=true \
    ro.odm.disable_m1_gw_ps_attach=true \
    ro.odm.dual_imsi_hplmn_cust=21421,26832,74807,73212,20404,46605,72207,73002,71606,20826 \
    ro.odm.multi.rild=false \
    ro.odm.phycomcfg_version=PPA_Lx2 \
    ro.odm.pwroff_card_if_tray_out=true \
    ro.odm.radio.elevator_config=1,0,1,1,0,0,1,0,1,0,0,0,0,0,0,0

# System_ext / Product properties
PRODUCT_SYSTEM_EXT_PROPERTIES += \
    sys.usb.controller=ff100000.dwc3 \
    sys.usb.configfs=1 \
    persist.sys.radio.huawei=true \
    persist.radio.defdualltecap=0 \
    persist.radio.defdualsimltemenu=true \
    persist.radio.modem.cap=09B9D52 \
    ro.config.hw_volte_on=true \
    ro.config.cl_volte_autoswitch=true \
    ro.config.del_default_link=false \
    ro.config.dns.two_threads=true \
    ro.config.dsds_mode=umts_gsm \
    ro.config.fast_switch_simslot=true \
    ro.config.full_network_support=false \
    ro.config.hisi_cdma_supported=false \
    ro.config.hw_ReduceSAR=false \
    ro.config.hw_dsdspowerup=true \
    ro.config.sup_lte_high_speed=false \
    ro.config.support_wcdma_modem1=true \
    ro.quick_broadcast_cardstatus=false \
    ro.face.sense_service.camera_id=1 \
    dalvik.vm.usap_pool_enabled=true \
    dalvik.vm.dex2oat-threads=4 \
    dalvik.vm.boot-dex2oat-threads=8 \
    dalvik.vm.background-dex2oat-threads=4 \
    dalvik.vm.background-dex2oat-cpu-set=0,1,2,3 \
    dalvik.vm.dex2oat-cpu-set=0,1,2,3,4,5 \
    ro.sys.fw.dex2oat_thread_count=4
