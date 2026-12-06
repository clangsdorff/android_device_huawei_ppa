#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

import struct

from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixup_remove,
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = []


def balong_ril_ims_pcscf(ctx, file, file_path, *args, **kwargs):
    # Balong never asks for or reports P-CSCF to the AP (its own IMS stack consumes it).
    # 1) SetCgdcontCmd: use the stock IMS CGDCONT format for APN "ims" (P-CSCF discovery, IM CN flag).
    # 2) setup and data call list responses: call the hook libshim_balong_pcscf stores at 0x12ab08.
    rx_va, rw_va, rx_end, slot_end = 0x68000, 0x10f000, 0x10f000, 0x12ab10
    patches = [
        (0x8aad0, 'e93340f9', 'cc0f0214'),
        (0x882f0, '3e670094', 'e4190294'),
        (0x90340, '2a470094', 'e0f90194'),
        (0x90f08, '38440094', 'fef60194'),
    ]
    caves = [
        (0x10ea00, 'e93340f928faffb0089933913f0100f10001899a21faff9021fc3a9119faff97'
                   'eb03002ae93340f928faffb0089933913f0100f10401899ae30f40f901faffb0'
                   '214c0e91ecf9ffb08ced32917f0100718101819ae0c30291e2031b2acdf7ff97'
                   '45f0fd17'),
        (0x10ea80, 'fd7bbea9fd030091584dfe97e01300b9f0000090108645f9700000b4e00318aa'
                   '00023fd6e01340b9fd7bc2a8c0035fd6'),
        (0x10eac0, 'fd7bbea9fd030091484dfe97e01300b9f0000090108645f9900000b4e0030191'
                   '1f1c00f900023fd6e01340b9fd7bc2a8c0035fd6'),
        (0x10eb00, 'fd7bbea9fd030091384dfe97e01300b9f0000090108645f9900000b4e0c30091'
                   '1f1c00f900023fd6e01340b9fd7bc2a8c0035fd6'),
    ]
    with open(file_path, 'r+b') as f:
        data = bytearray(f.read())
        phoff, = struct.unpack_from('<Q', data, 0x20)
        phnum, = struct.unpack_from('<H', data, 0x38)
        loads = {}
        for i in range(phnum):
            o = phoff + i * 56
            if struct.unpack_from('<I', data, o)[0] == 1:
                loads[struct.unpack_from('<Q', data, o + 16)[0]] = o
        if rx_va not in loads or rw_va not in loads:
            raise ValueError(f'{file_path}: unexpected libbalong-ril layout')
        rx = loads[rx_va]
        rx_off, = struct.unpack_from('<Q', data, rx + 8)
        rx_filesz, rx_memsz = struct.unpack_from('<QQ', data, rx + 32)
        rw_memsz, = struct.unpack_from('<Q', data, loads[rw_va] + 40)
        if rx_filesz != 0xa69f0 or rx_memsz != 0xa69f0 or rw_memsz != 0x1bb04:
            raise ValueError(f'{file_path}: unexpected libbalong-ril segments')

        def off(va):
            return rx_off + va - rx_va

        if any(data[off(caves[0][0]):off(rx_end)]):
            raise ValueError(f'{file_path}: cave not empty')
        for va, old, new in patches:
            if data[off(va):off(va) + 4].hex() != old:
                raise ValueError(f'{file_path}: unexpected code at {va:#x}')
            data[off(va):off(va) + 4] = bytes.fromhex(new)
        for va, code in caves:
            code = bytes.fromhex(code)
            data[off(va):off(va) + len(code)] = code
        struct.pack_into('<QQ', data, rx + 32, rx_end - rx_va, rx_end - rx_va)
        struct.pack_into('<Q', data, loads[rw_va] + 40, slot_end - rw_va)
        f.seek(0)
        f.write(data)


def keystore_empty_blobs(ctx, file, file_path, *args, **kwargs):
    # BuildFinalInput runs memcpy_s(len=0) for a blob with a non-null data pointer and fails with -41.
    # Treat a zero length blob as absent in HisiKmFinish and in both BuildFinalInput blob copies.
    patches = [
        ('a80240f9880000b5', 'a80640f9880000b5'),
        ('680240f9480100b4', '680640f9480100b4'),
        ('f80240f9b80200b4e80640f9', 'f82240a9b80200b4880200b4'),
        ('980240f9780300b4880640f9', '982240a9780300b4480300b4'),
    ]
    with open(file_path, 'r+b') as f:
        data = f.read()
        for old, new in patches:
            old = bytes.fromhex(old)
            if data.count(old) != 1:
                raise ValueError(f'{file_path}: unexpected keystore code {old.hex()}')
            data = data.replace(old, bytes.fromhex(new))
        f.seek(0)
        f.write(data)


def libril_hidl_instances(ctx, file, file_path, *args, **kwargs):
    # libvintf drops HIDL radio slotN/default as deprecated on FCM 7+, rename them to hisiN/hisi
    # and let android.hardware.radio-service.ppa serve the AIDL slotN/default instances.
    patches = [
        (0x520cc, b'slot1\0', b'hisi1\0'),
        (0x5650c, b'slot2\0', b'hisi2\0'),
        (0x5e903, b'slot3\0', b'hisi3\0'),
        (0x5b2af, b'default\0', b'hisi\0\0\0\0'),
        (0xc7008, b'slot\0\0', b'hisi\0\0'),
        (0xc700e, b'slot1\0', b'hisi1\0'),
    ]
    with open(file_path, 'r+b') as f:
        data = bytearray(f.read())
        phoff, = struct.unpack_from('<Q', data, 0x20)
        phnum, = struct.unpack_from('<H', data, 0x38)
        loads = []
        for i in range(phnum):
            o = phoff + i * 56
            if struct.unpack_from('<I', data, o)[0] == 1:
                p_offset, p_vaddr = struct.unpack_from('<QQ', data, o + 8)
                p_filesz, = struct.unpack_from('<Q', data, o + 32)
                loads.append((p_vaddr, p_offset, p_filesz))

        def off(va):
            for vaddr, offset, filesz in loads:
                if vaddr <= va < vaddr + filesz:
                    return offset + va - vaddr
            raise ValueError(f'{file_path}: {va:#x} not in a LOAD segment')

        for va, old, new in patches:
            o = off(va)
            if data[o:o + len(old)] != old:
                raise ValueError(f'{file_path}: unexpected bytes at {va:#x}')
            data[o:o + len(new)] = new
        f.seek(0)
        f.write(data)


def omx_vdec_buffer_usage(ctx, file, file_path, *args, **kwargs):
    # OMX.hisi.video.decoder lacks Dynamic ANW Buffer mode so ACodec stays in
    # kPortModePresetANWBuffer and rejects setOutputSurface() from TextureView
    # to SurfaceView unless initial buffers already carry HW_COMPOSER | HW_TEXTURE (0x900).
    patches = (
        ('4ff00050e86041f60c30215c4ff01050002908bf4ff00050e860',
         '41f60c30215c4ff01050002908bf4ff0005040f4106000bfe860'),
        ('a80e00b9e96a69383f0100710980a4520801891aa80e00b9',
         'e96a69383f0100710980a4520801891a08012411a80e00b9'),
    )
    with open(file_path, 'r+b') as f:
        data = f.read()
        for old_hex, new_hex in patches:
            old = bytes.fromhex(old_hex)
            if data.count(old) == 1:
                data = data.replace(old, bytes.fromhex(new_hex), 1)
                f.seek(0)
                f.write(data)
                return
        raise ValueError(f'{file_path}: unexpected getAndroidNativeBufferUsage code')


blob_fixups: blob_fixups_user_type = {
    'odm/lib64/hwcam/hwcam.kirin710.m.PPA.so': blob_fixup()
        .add_needed('libshim_hwcam_looper.so')
        .remove_needed('libhidltransport.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so')
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so')
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v29.so')
        .replace_needed('libui.so', 'libui-v29.so'),
    (
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C441FAH.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C441FZB.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C441UVO.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C483DBC.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C483DVY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C562EOY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C562QVV.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C562YGA.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C585GFIP.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C585WGUP.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C628BDH.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C628JWG.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C628UVO.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C645UAI.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C645WMR.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C645XBA.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C648EOY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.p.C648YGA.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C441FAH.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C441FZB.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C441UVO.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C483DBC.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C483DVY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C562EOY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C562QVV.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C562YGA.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C585GFIP.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C585WGUP.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C628BDH.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C628JWG.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C628UVO.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C645UAI.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C645WMR.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C645XBA.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C648EOY.so',
        'odm/lib64/hwcam/hwcam.kirin710.PPA.s.C648YGA.so',
        'vendor/lib64/libcamera_perftrace.so',
        'vendor/lib64/libperfhub_service.so',
    ): blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v29.so'),
    'odm/lib64/skhynix_luna_engine.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/hw/hwcomposer.kirin710.so': blob_fixup()
        .binary_regex_replace(
            b'\x01\x00\x00\x00\x00\x00\x00\x00\x02\x00\x00\x00\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00',
            b'\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x01\x00\x00\x00\x02\x00\x00\x00\x00\x00\x00\x00'),
    (
        'vendor/bin/activity_recognition_service',
        'vendor/bin/fusion_daemon',
        'vendor/bin/hinetmanager',
        'vendor/bin/hw/vendor.huawei.hardware.graphics.mediacomm@2.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.hisupl@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.hwsecurity-service',
        'vendor/bin/hw/vendor.huawei.hardware.modempatch@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.tp@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.wifi@1.1-service',
        'vendor/bin/modemchr',
        'vendor/lib/hw/vendor.huawei.hardware.graphics.mediacomm@2.0-impl.so',
        'vendor/lib/libgpucommon_vendor_client.so',
        'vendor/lib/libmediacomm@2.0-client.so',
        'vendor/lib/libperfgenius_vendor_client.so',
        'vendor/lib/vendor.huawei.hardware.graphics.gpucommon@1.0.so',
        'vendor/lib/vendor.huawei.hardware.graphics.hwcinterface@1.0.so',
        'vendor/lib/vendor.huawei.hardware.graphics.mediacomm@2.0.so',
        'vendor/lib/vendor.huawei.hardware.graphics.mediacomm@2.1.so',
        'vendor/lib/vendor.huawei.hardware.hwdisplay.displayengine@1.0.so',
        'vendor/lib/vendor.huawei.hardware.hwdisplay.displayengine@1.1.so',
        'vendor/lib/vendor.huawei.hardware.hwdisplay.displayengine@1.2.so',
        'vendor/lib/vendor.huawei.hardware.perfgenius@2.0.so',
        'vendor/lib64/hw/hicam.hal.service.so',
        'vendor/lib64/hw/vendor.huawei.hardware.activity_recognition@1.1-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.gnss@2.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.graphics.mediacomm@2.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.hisupl@1.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.libteec@3.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.perfgenius@2.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.tp@1.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.wifi@1.1-impl.so',
        'vendor/lib64/libai_client.so',
        'vendor/lib64/libcamerabuffer.so',
        'vendor/lib64/libgpucommon_vendor_client.so',
        'vendor/lib64/libmediacomm@2.0-client.so',
        'vendor/lib64/libperfgenius_vendor_client.so',
        'vendor/lib64/vendor.huawei.hardware.activity_recognition@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.activity_recognition@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.ai@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.ai@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.ai@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.ai@2.0.so',
        'vendor/lib64/vendor.huawei.hardware.ai@2.1.so',
        'vendor/lib64/vendor.huawei.hardware.ai@3.0.so',
        'vendor/lib64/vendor.huawei.hardware.ai@3.1.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwfacerecognize@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwfacerecognize@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwsecurefacerecognize@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.camera.camResource.orbService@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.camera.camResource@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.camera.camResource@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.camera.camResource@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.camera.camResource@1.3.so',
        'vendor/lib64/vendor.huawei.hardware.camera.cfgsvr@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.camera.cfgsvr@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.3.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.4.so',
        'vendor/lib64/vendor.huawei.hardware.fusd@1.5.so',
        'vendor/lib64/vendor.huawei.hardware.gnss@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.gnss@2.0.so',
        'vendor/lib64/vendor.huawei.hardware.graphics.gpucommon@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.graphics.hwcinterface@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.graphics.mediacomm@2.0.so',
        'vendor/lib64/vendor.huawei.hardware.graphics.mediacomm@2.1.so',
        'vendor/lib64/vendor.huawei.hardware.hinetmanager@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hisiradio@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hisiradio@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.hisiradio@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.hisiradio@1.3.so',
        'vendor/lib64/vendor.huawei.hardware.hisupl@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.huaweiantitheft@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.huaweisigntool@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hwdisplay.displayengine@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hwdisplay.displayengine@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.hwdisplay.displayengine@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.hwdisplay@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hwstp@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.iked@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.libteec@3.0.so',
        'vendor/lib64/vendor.huawei.hardware.modemchr@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.modempatch@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.nfc@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.otasimlock@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.otasimlock@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.perfgenius@2.0.so',
        'vendor/lib64/vendor.huawei.hardware.radio.chr@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.radio.deprecated@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.radio.ims@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.radio.ims@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.radio.ims@1.2.so',
        'vendor/lib64/vendor.huawei.hardware.radio@2.0.so',
        'vendor/lib64/vendor.huawei.hardware.sensors@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.tp@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.wifi@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.wifi@1.1.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so'),
    (
        'vendor/bin/atcmdserver',
        'vendor/lib64/hw/android.hardware.keymaster@3.0-impl.so',
        'vendor/lib64/libkeymaster3device.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    'vendor/bin/hiaiserver': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so'),
    'vendor/bin/wpa_supplicant_hisi': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .replace_needed('libssl.so', 'libssl-v29.so'),
    'vendor/lib64/vendor.huawei.hardware.wifi.supplicant@3.0.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so'),
    'vendor/bin/hignss_1102a': blob_fixup()
        .remove_needed('libhidltransport.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .replace_needed('libssl.so', 'libssl-v29.so'),
    (
        'vendor/bin/hivwserver',
        'vendor/lib/libhivwservice.so',
        'vendor/lib64/libhivwservice.so',
    ): blob_fixup()
        .replace_needed('libbinder.so', 'libbinder-v29.so'),
    (
        'vendor/bin/hw/android.hardware.drm@1.2-service.widevine',
        'vendor/bin/hw/vendor.huawei.hardware.otasimlock@1.1-service',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so'),
    (
        'vendor/bin/hw/android.hardware.gatekeeper@1.0-service',
        'vendor/bin/hw/android.hardware.keymaster@3.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.gnss@2.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.hwdisplay@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.libteec@3.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.sensors@1.0-service',
        'vendor/lib64/hw/android.hardware.gatekeeper@1.0-impl.so',
        'vendor/lib64/hw/hicam.hal.bz.so',
        'vendor/lib64/hw/vendor.huawei.hardware.hwdisplay@1.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.sensors@1.0-impl.so',
        'vendor/lib64/libai_framework.so',
        'vendor/lib64/libai_hcs.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so'),
    (
        'vendor/bin/iked',
        'vendor/lib64/libcommril.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    'vendor/lib64/hw/keystore.kirin710.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .call(keystore_empty_blobs),
    'vendor/lib64/libril.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .call(libril_hidl_instances),
    (
        'vendor/bin/teecd',
        'vendor/lib64/hw/gatekeeper.kirin710.so',
        'vendor/lib64/hw/vendor.huawei.hardware.hwdisplay.displayengine@1.2-impl.so',
        'vendor/lib64/libai_crypto.so',
        'vendor/lib64/libbalong-ril-1.so',
        'vendor/lib64/libbalong-ril-2.so',
        'vendor/lib64/libfacsignedapi_share.so',
        'vendor/lib64/liboeminfo.so',
        'vendor/lib64/libsl_fp_nosec.so',
    ): blob_fixup()
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    'vendor/lib64/libbalong-ril.so': blob_fixup()
        .add_needed('libshim_balong_pcscf.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .call(balong_ril_ims_pcscf),
    (
        'vendor/lib/hw/gralloc.kirin710.so',
        'vendor/lib64/hw/gralloc.kirin710.so',
        'vendor/lib64/soundfx/liboffloadvisualizer.so',
    ): blob_fixup()
        .remove_needed('libhwbinder.so'),
    (
        'vendor/lib/hw/hwcomposer.kirin710.so',
        'vendor/lib64/hw/hwcomposer.kirin710.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so')
        .replace_needed('libui.so', 'libui-v29.so'),
    (
        'vendor/lib/libOMX.hisi.media.common.so',
        'vendor/lib64/libOMX.hisi.media.common.so',
    ): blob_fixup()
        .remove_needed('libhwbinder.so')
        .replace_needed('libui.so', 'libui-v29.so'),
    (
        'vendor/lib/libOMX.hisi.video.decoder.so',
        'vendor/lib64/libOMX.hisi.video.decoder.so',
    ): blob_fixup()
        .replace_needed('libui.so', 'libui-v29.so')
        .call(omx_vdec_buffer_usage),
    (
        'vendor/lib/libbinder-v29.so',
        'vendor/lib64/libbinder-v29.so',
    ): blob_fixup()
        .fix_soname(),
    (
        'vendor/lib/libcrypto-v29.so',
        'vendor/lib64/libcrypto-v29.so',
    ): blob_fixup()
        .fix_soname(),
    'vendor/lib/libmultidrm.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .replace_needed('libprotobuf-cpp-lite.so', 'libprotobuf-cpp-lite-v29.so'),
    (
        'vendor/lib/libprotobuf-cpp-lite-v29.so',
        'vendor/lib64/libprotobuf-cpp-lite-v29.so',
    ): blob_fixup()
        .fix_soname(),
    (
        'vendor/lib/libui-v29.so',
        'vendor/lib64/libui-v29.so',
    ): blob_fixup()
        .fix_soname()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so'),
    'vendor/lib64/hwcam/hwcam.services.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libui.so', 'libui-v29.so'),
    'vendor/lib64/libafehalASOK9A1100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalASOK9A1110.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalASOK9A1300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalASOK9D1300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalASOK9D1310.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalHARY691100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalHARY861100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalHULK911100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalJACK691300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalJHSN691100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalJHSN691300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalJHSN861300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalPOTR691100.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalPOTR861300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalSTAK691300.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libafehalSTAK911100.so': blob_fixup()
        .fix_soname(),
    (
        'vendor/lib64/libai_caffe.so',
        'vendor/lib64/libhiai_client.so',
        'vendor/lib64/libhiai_hcs.so',
        'vendor/lib64/libhiai_server.so',
    ): blob_fixup()
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so'),
    (
        'vendor/lib64/libgnss_higeo20_1102a.so',
        'vendor/lib64/libracoon2.so',
    ): blob_fixup()
        .replace_needed('libcrypto.so', 'libcrypto-v29.so')
        .replace_needed('libssl.so', 'libssl-v29.so'),
    'vendor/lib64/libhiai_common.so': blob_fixup()
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so')
        .replace_needed('libprotobuf-cpp-lite.so', 'libprotobuf-cpp-lite-v29.so'),
    'vendor/lib64/libhiai_hidl_server.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so'),
    'vendor/lib64/libprotobuf-cpp-full-v29.so': blob_fixup()
        .fix_soname(),
    'vendor/lib64/libssl-v29.so': blob_fixup()
        .fix_soname()
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    'vendor/lib64/libFaceBeautyMeiwo.so': blob_fixup()
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    'vendor/lib64/libcamera_algo.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .replace_needed('libui.so', 'libui-v29.so')
        .replace_needed('libyuv.so', 'libyuv-v29.so'),
    (
        'vendor/lib64/libcamera_ivp.so',
        'vendor/lib64/libscenedetection.so',
    ): blob_fixup()
        .replace_needed('libui.so', 'libui-v29.so'),
    'vendor/lib64/libcie.so': blob_fixup()
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so')
        .replace_needed('libui.so', 'libui-v29.so'),
    'vendor/lib64/libhiai_hidl.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libprotobuf-cpp-full.so', 'libprotobuf-cpp-full-v29.so'),
    (
        'vendor/lib64/vendor.huawei.hardware.hwfactoryinterface@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.hwfactoryinterface@1.1.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so'),
    (
        'vendor/lib64/libfairlight.so',
        'vendor/lib64/librawhdr.so',
        'vendor/lib64/libyuv-v29.so',
    ): blob_fixup()
        .fix_soname(),
    'vendor/lib64/libdcamera_effect.so': blob_fixup()
        .add_needed('liblog.so'),
}  # fmt: skip


def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_vendor' if partition in ('vendor', 'odm') else None


def lib_fixup_v29_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_v29' if partition == 'vendor' else None


lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (
        'activity_recognition.default',
        'android.hardware.drm@1.2-service.widevine',
        'android.hardware.gatekeeper@1.0-impl',
        'android.hardware.gatekeeper@1.0-service',
        'android.hardware.keymaster@3.0-impl',
        'android.hardware.keymaster@3.0-service',
        'libOMX_Core',
        'libOpenCL',
        'libeffects',
        'libhwc2on1adapter',
        'libhwc2onfbadapter',
        'libminijail',
        'liboemcrypto',
        'libril',
        'librilutils',
        'libstagefrighthw',
        'libstdc++',
        'rild',
        'sensors.default',
        'sound_trigger.primary.default',
    ): lib_fixup_vendor_suffix,
    (
        'android.hardware.audio.common@5.0',
        'android.hardware.audio.effect@5.0',
        'android.hardware.audio@5.0',
        'android.hardware.bluetooth.audio@2.0',
        'android.hardware.camera.device@1.0',
        'android.hardware.camera.device@3.2',
        'android.hardware.camera.device@3.3',
        'android.hardware.camera.device@3.4',
        'android.hardware.camera.device@3.5',
        'android.hardware.graphics.allocator@3.0',
        'android.hardware.neuralnetworks@1.0',
        'android.hardware.neuralnetworks@1.1',
        'android.hardware.neuralnetworks@1.2',
        'android.hardware.nfc@1.0',
        'android.hardware.radio@1.0',
        'android.hardware.radio@1.1',
        'android.hardware.radio@1.2',
        'android.hardware.radio@1.3',
        'android.hardware.radio@1.4',
        'android.hardware.soundtrigger@2.0-core',
        'libbinderthreadstate',
        'libkeymaster_messages',
        'libnetutils',
        'libunwindstack',
    ): lib_fixup_v29_suffix,
    # not visible to vendor modules, installed from device.mk
    'android.hardware.wifi.supplicant@1.2': lib_fixup_remove,
}

module = ExtractUtilsModule(
    'ppa',
    'huawei',
    namespace_imports=namespace_imports,
    lib_fixups=lib_fixups,
    blob_fixups=blob_fixups,
)

if __name__ == '__main__':
    utils = ExtractUtils.device(module)
    utils.run()
