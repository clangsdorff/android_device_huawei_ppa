# PixelOS device tree for Huawei P Smart 2021 (PPA-LX2)

**Status**
- PixelOS 17 QPR2 (Android 17) on the stock EMUI 10.1.1.176 vendor and the 4.14 kernel.
- Most HALs are the stock Kirin 710A blobs. Audio uses the wrapper and service in `hardware/audio/` over the stock primary HAL, gralloc mapper in `hardware/gralloc/`, fingerprint the Silead HAL in `hardware/fingerprint/`, bluetooth the HCI HAL in `hardware/bluetooth/`, and radio the AIDL compat service in `hardware/radio/`. Allocator and composer use the AOSP impls.
- SELinux is enforcing.

# Building

1. Sync PixelOS:
```
repo init -u https://github.com/PixelOS-AOSP/android_manifest.git -b seventeen-qpr2 --git-lfs
```
2. Copy `local_manifests/ppa.xml` to `.repo/local_manifests/ppa.xml` and sync:
```
repo sync -c -j$(nproc --all) --force-sync --no-clone-bundle --no-tags
```
3. Apply the tree patches (and optionally feature patches):
```
./device/huawei/ppa/patches/apply.sh
./device/huawei/ppa/features/apply.sh
```
Use `patches/apply.sh --reset` after a patch in `patches/` or `features/` was changed or removed, it detaches the patched projects to the manifest revision before applying. Run `features/apply.sh` again after it.

4. Build:
```
source build/envsetup.sh
lunch custom_ppa-cp4a-userdebug
m bootimage superimage
```

# Flashing

From an unlocked fastboot:
```
fastboot flash boot boot.img
fastboot -S 256M flash super super.img
```

# Blobs

`proprietary-files.txt` is extracted from PPA-LX2 10.1.1.176 with `extract-files.py`. To regenerate the vendor tree from an extracted firmware dump:
```
./extract-files.py /path/to/dump
```

# Patches

`patches/<project>/` holds the patches for the synced tree, the directory name is the project path with `/` replaced by `_`. Only framework, app and build system changes are left there. What the 4.14 kernel and the Android 10 vendor need lives in the kernel, the vendor blobs and this tree, so build all three together. The Aperture camera modes live in the `lineage-24.0-huawei` branch of the Aperture fork.

**Credits**
- LineageOS for `extract-utils` and the device tree layout
- PixelOS
- phhusson and TrebleDroid, cawilliamson (treble_restlessos), ponces and ChonDoit for the legacy kernel patches
- crDroid and ParanoidAndroid for pocket lock
- LuK1337, Luofan Chen and Frost for the AOSP `libradiocompat` IMEI and logical channel fixes
- Saikrishna1504 (`QPR2-A17-Staging`) for the `build_blueprint` `remote_enabled` patch

**Device & Notes**
- Device: Huawei P Smart 2021 (PPA-LX2), Kirin 710A (kirin710)
- Kernel: [ppa-lx2-kernel](https://github.com/clangsdorff/ppa-lx2-kernel)
