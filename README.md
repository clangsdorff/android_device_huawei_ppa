# crDroid device tree for Huawei P Smart 2021 (PPA-LX2)

**Status**
- crDroid 17.0 (Android 17) on the stock EMUI 10.1.1.176 vendor and the 4.14 kernel.
- Most HALs are the stock Kirin 710A blobs. Audio, gralloc, composer, soundtrigger, keymaster and gatekeeper use the AOSP passthrough impls, the audio service is built from `audio/`, fingerprint uses the Silead HAL in `fingerprint/`, bluetooth the HCI HAL in `bluetooth/`.
- SELinux is enforcing.

# Building

1. Sync crDroid:
```
repo init -u https://github.com/crdroidandroid/android.git -b 17.0 --git-lfs
```
2. Add the device repos to `.repo/local_manifests/ppa.xml` and sync:
```xml
<?xml version="1.0" encoding="UTF-8"?>
<manifest>
    <remote name="clangsdorff" fetch="https://github.com/clangsdorff" />
    <project path="device/huawei/ppa" name="android_device_huawei_ppa" remote="clangsdorff" revision="main" />
    <project path="vendor/huawei/ppa" name="proprietary_vendor_huawei_ppa" remote="clangsdorff" revision="main" />
    <project path="kernel/huawei/kirin710" name="ppa-lx2-kernel" remote="clangsdorff" revision="main" />
</manifest>
```
```
repo sync -c -j$(nproc --all) --force-sync --no-clone-bundle --no-tags
```
3. Apply the tree patches:
```
./device/huawei/ppa/patches/apply.sh
```
Use `apply.sh --reset` after a patch in `patches/` was changed or removed, it detaches the patched projects to the manifest revision before applying.

4. Build:
```
source build/envsetup.sh
lunch lineage_ppa-cp2a-userdebug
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

`patches/<project>/` holds the patches for the synced tree, the directory name is the project path with `/` replaced by `_`. They make Android 17 run on the 4.14 kernel and the Android 10 vendor (session keyring, cgroup v1 and sdcardfs fallbacks), add the radio 1.0 compat for balong-ril and the Huawei camera streams. The Aperture camera modes live in the `lineage-24.0-huawei` branch of the Aperture fork.

**Credits**
- LineageOS for `extract-utils` and the device tree layout
- crDroid
- phhusson and TrebleDroid, cawilliamson (treble_restlessos), ponces and ChonDoit for the legacy kernel patches

**Device & Notes**
- Device: Huawei P Smart 2021 (PPA-LX2), Kirin 710A (kirin710)
- Kernel: [ppa-lx2-kernel](https://github.com/clangsdorff/ppa-lx2-kernel)
