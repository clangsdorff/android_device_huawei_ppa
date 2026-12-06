#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/huawei/ppa

# Architecture (Kirin 710A: 4x Cortex-A73 + 4x Cortex-A53, ARMv8.0-A without dotprod)
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_VARIANT := cortex-a53

TARGET_2ND_ARCH := arm
TARGET_2ND_ARCH_VARIANT := armv8-a
TARGET_2ND_CPU_ABI := armeabi-v7a
TARGET_2ND_CPU_ABI2 := armeabi
TARGET_2ND_CPU_VARIANT := cortex-a53

# Platform
BOARD_VENDOR := huawei
TARGET_BOARD_PLATFORM := kirin710
TARGET_BOOTLOADER_BOARD_NAME := kirin710
TARGET_NO_BOOTLOADER := true
TARGET_NO_RADIOIMAGE := true

# Bluetooth
BOARD_HAVE_BLUETOOTH := true

# Audio (stock hal uses the android 10 audio_port_config layout)
$(call soong_config_set_bool,android_hardware_audio,skip_speaker_layout_channel_mask_field,true)

# Display / Graphics
TARGET_SCREEN_DENSITY := 420
TARGET_USES_VULKAN := false

# Legacy ION & Gralloc 2.x (4.14 kernel / Android 10 vendor)
$(call soong_config_set_bool,libion,legacy_impl,true)
$(call soong_config_set_bool,libui,legacy_gralloc,true)

# Soundtrigger impl compile_multilib follows audioserver
AUDIOSERVER_MULTILIB := first

# Kernel 4.14 lacks userfaultfd minor-fault support required by ART UFFD GC
OVERRIDE_ENABLE_UFFD_GC := false

# Kernel
TARGET_KERNEL_SOURCE := kernel/huawei/kirin710
TARGET_KERNEL_CONFIG := ppa_lx2_defconfig
BOARD_KERNEL_IMAGE_NAME := Image.gz
TARGET_KERNEL_CLANG_COMPILE := true
TARGET_KERNEL_CLANG_PATH := $(abspath prebuilts/clang/kernel/linux-x86/clang-r450784d)
TARGET_KERNEL_LLVM_BINUTILS := true
PPA_HOST_GCC := $(abspath prebuilts/gcc/linux-x86/host/x86_64-linux-glibc2.17-4.8)
PPA_HOST_CFLAGS := --sysroot=$(PPA_HOST_GCC)/sysroot -B$(PPA_HOST_GCC)/lib/gcc/x86_64-linux/4.8.3 -L$(PPA_HOST_GCC)/lib/gcc/x86_64-linux/4.8.3 -L$(PPA_HOST_GCC)/x86_64-linux/lib64 -fuse-ld=lld
TARGET_KERNEL_ADDITIONAL_FLAGS := \
    HOSTCC="$(TARGET_KERNEL_CLANG_PATH)/bin/clang $(PPA_HOST_CFLAGS)" \
    HOSTCXX="$(TARGET_KERNEL_CLANG_PATH)/bin/clang++ $(PPA_HOST_CFLAGS)" \
    LD=$(TARGET_KERNEL_CLANG_PATH)/bin/ld.lld \
    LLVM_AR=$(TARGET_KERNEL_CLANG_PATH)/bin/llvm-ar \
    LLVM_DIS=$(TARGET_KERNEL_CLANG_PATH)/bin/llvm-dis
BOARD_KERNEL_SEPARATED_DTBO := false

# Boot image (matching stock 13_BOOT.img header v2; pass --dtb explicitly to avoid duplicate --dtb)
TARGET_PREBUILT_DTB := $(DEVICE_PATH)/prebuilt/dtb/dtb.img
BOARD_BOOT_HEADER_VERSION := 2
BOARD_KERNEL_BASE := 0x00000000
BOARD_KERNEL_PAGESIZE := 2048
BOARD_KERNEL_OFFSET := 0x00080000
BOARD_RAMDISK_OFFSET := 0xba000000
BOARD_SECOND_OFFSET := 0x00f00000
BOARD_TAGS_OFFSET := 0xba800000
BOARD_DTB_OFFSET := 0x01f00000
BOARD_KERNEL_CMDLINE := loglevel=4 page_tracker=on unmovable_isolate1=2:192M,3:224M,4:256M printktimer=0xfff0a000,0x534,0x538
BOARD_MKBOOTIMG_ARGS := \
    --dtb $(TARGET_PREBUILT_DTB) \
    --kernel_offset $(BOARD_KERNEL_OFFSET) \
    --ramdisk_offset $(BOARD_RAMDISK_OFFSET) \
    --second_offset $(BOARD_SECOND_OFFSET) \
    --tags_offset $(BOARD_TAGS_OFFSET) \
    --dtb_offset $(BOARD_DTB_OFFSET) \
    --header_version $(BOARD_BOOT_HEADER_VERSION) \
    --os_version 10.0.0 \
    --os_patch_level 2020-11

# Partitions
TARGET_NO_RECOVERY := true
BOARD_USES_METADATA_PARTITION := true
BOARD_FLASH_BLOCK_SIZE := 4096
BOARD_BOOTIMAGE_PARTITION_SIZE := 33554432
BOARD_CACHEIMAGE_PARTITION_SIZE := 109051904

# Dynamic partitions (matching Kirin 710A DTB /firmware/android/fstab)
BOARD_SUPER_PARTITION_SIZE := 4764729344
BOARD_SUPER_PARTITION_GROUPS := huawei_dynamic_partitions
BOARD_SUPER_PARTITION_BLOCK_DEVICES := super
BOARD_SUPER_PARTITION_METADATA_DEVICE := super
BOARD_HUAWEI_DYNAMIC_PARTITIONS_SIZE := 4760535040
BOARD_HUAWEI_DYNAMIC_PARTITIONS_PARTITION_LIST := \
    system \
    vendor \
    odm

# Filesystems (4K EROFS pcluster for 4.14 kernel compatibility)
BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_ODMIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := f2fs
BOARD_CACHEIMAGE_FILE_SYSTEM_TYPE := ext4
TARGET_USERIMAGES_USE_EXT4 := true
TARGET_USERIMAGES_USE_F2FS := true
BOARD_EROFS_COMPRESSOR := lz4
BOARD_EROFS_PCLUSTER_SIZE := 4096

TARGET_COPY_OUT_VENDOR := vendor
TARGET_COPY_OUT_ODM := odm
TARGET_COPY_OUT_PRODUCT := system/product
TARGET_COPY_OUT_SYSTEM_EXT := system/system_ext

# Properties
TARGET_SYSTEM_EXT_PROP += $(DEVICE_PATH)/system_ext.prop
TARGET_VENDOR_PROP += $(DEVICE_PATH)/vendor.prop

# RIL (stock huawei rild)
ENABLE_VENDOR_RIL_SERVICE := true

# Security patch
VENDOR_SECURITY_PATCH := 2020-11-01

# SELinux (stock blobs read non-vendor prefixed props)
BUILD_BROKEN_VENDOR_PROPERTY_NAMESPACE := true
BOARD_VENDOR_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/vendor
SYSTEM_EXT_PRIVATE_SEPOLICY_DIRS += $(DEVICE_PATH)/sepolicy/private

# Vendor api level (the camera hal rejects requests with metadata tags newer than android 10)
BOARD_API_LEVEL_PROP_OVERRIDE := 29

# VINTF
DEVICE_MANIFEST_FILE := $(DEVICE_PATH)/configs/vintf/manifest.xml
DEVICE_MATRIX_FILE := $(DEVICE_PATH)/configs/vintf/compatibility_matrix.xml
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE := $(DEVICE_PATH)/configs/vintf/framework_compatibility_matrix.xml

# Verified boot (tethered fastboot uses stock vbmeta; signing keys auto-loaded from vendor/lineage-priv/keys)
BOARD_AVB_ENABLE := false

# Wi-Fi (Hi1102A via NL80211)
BOARD_WLAN_DEVICE := wlan0
WPA_SUPPLICANT_VERSION := VER_0_8_X
BOARD_WPA_SUPPLICANT_DRIVER := NL80211
BOARD_HOSTAPD_DRIVER := NL80211
