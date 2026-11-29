#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-FileCopyrightText: 2026 Langsdorff
# SPDX-License-Identifier: Apache-2.0
#

from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = []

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
        'vendor/lib/android.hardware.graphics.allocator@3.0.so',
        'vendor/lib/android.hardware.graphics.bufferqueue@1.0.so',
        'vendor/lib/android.hardware.media.omx@1.0.so',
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
        'vendor/lib64/android.hardware.audio.common@2.0.so',
        'vendor/lib64/android.hardware.audio.common@5.0.so',
        'vendor/lib64/android.hardware.audio.effect@5.0.so',
        'vendor/lib64/android.hardware.audio@5.0.so',
        'vendor/lib64/android.hardware.bluetooth.a2dp@1.0.so',
        'vendor/lib64/android.hardware.bluetooth.audio@2.0.so',
        'vendor/lib64/android.hardware.camera.device@1.0.so',
        'vendor/lib64/android.hardware.camera.device@3.2.so',
        'vendor/lib64/android.hardware.camera.device@3.3.so',
        'vendor/lib64/android.hardware.camera.device@3.4.so',
        'vendor/lib64/android.hardware.camera.device@3.5.so',
        'vendor/lib64/android.hardware.graphics.allocator@3.0.so',
        'vendor/lib64/android.hardware.neuralnetworks@1.0.so',
        'vendor/lib64/android.hardware.neuralnetworks@1.1.so',
        'vendor/lib64/android.hardware.neuralnetworks@1.2.so',
        'vendor/lib64/android.hardware.nfc@1.0.so',
        'vendor/lib64/android.hardware.radio@1.0.so',
        'vendor/lib64/android.hardware.radio@1.1.so',
        'vendor/lib64/android.hardware.radio@1.2.so',
        'vendor/lib64/android.hardware.radio@1.3.so',
        'vendor/lib64/android.hardware.radio@1.4.so',
        'vendor/lib64/camera.device@1.0-impl.so',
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
        'vendor/lib64/vendor.huawei.hardware.audioremote@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwfacerecognize@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwfacerecognize@1.1.so',
        'vendor/lib64/vendor.huawei.hardware.biometrics.hwsecurefacerecognize@1.0.so',
        'vendor/lib64/vendor.huawei.hardware.bluetooth@1.0.so',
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
        'vendor/bin/hw/android.hardware.media.omx@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.audio@5.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.otasimlock@1.1-service',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so'),
    (
        'vendor/bin/hw/android.hardware.gatekeeper@1.0-service',
        'vendor/bin/hw/android.hardware.graphics.allocator@2.0-service',
        'vendor/bin/hw/android.hardware.keymaster@3.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.bluetooth@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.gnss@2.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.hwdisplay@1.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.libteec@3.0-service',
        'vendor/bin/hw/vendor.huawei.hardware.sensors@1.0-service',
        'vendor/lib/hw/android.hardware.graphics.allocator@2.0-impl.so',
        'vendor/lib/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so',
        'vendor/lib64/android.hardware.camera.provider@2.4-external.so',
        'vendor/lib64/android.hardware.camera.provider@2.4-legacy.so',
        'vendor/lib64/android.hardware.soundtrigger@2.0-core.so',
        'vendor/lib64/camera.device@3.2-impl.so',
        'vendor/lib64/camera.device@3.3-impl.so',
        'vendor/lib64/camera.device@3.4-external-impl.so',
        'vendor/lib64/camera.device@3.4-impl.so',
        'vendor/lib64/camera.device@3.5-external-impl.so',
        'vendor/lib64/camera.device@3.5-impl.so',
        'vendor/lib64/hw/android.hardware.audio.effect@5.0-impl.so',
        'vendor/lib64/hw/android.hardware.audio@5.0-impl.so',
        'vendor/lib64/hw/android.hardware.camera.provider@2.4-impl.so',
        'vendor/lib64/hw/android.hardware.gatekeeper@1.0-impl.so',
        'vendor/lib64/hw/android.hardware.graphics.allocator@2.0-impl.so',
        'vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so',
        'vendor/lib64/hw/hicam.hal.bz.so',
        'vendor/lib64/hw/vendor.huawei.hardware.bluetooth@1.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.hwdisplay@1.0-impl.so',
        'vendor/lib64/hw/vendor.huawei.hardware.sensors@1.0-impl.so',
        'vendor/lib64/libai_framework.so',
        'vendor/lib64/libai_hcs.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so'),
    'vendor/bin/hw/android.hardware.graphics.composer@2.2-service': blob_fixup()
        .remove_needed('libhidltransport.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so'),
    (
        'vendor/bin/iked',
        'vendor/lib64/hw/keystore.kirin710.so',
        'vendor/lib64/libcommril.so',
        'vendor/lib64/libril.so',
    ): blob_fixup()
        .remove_needed('libhidltransport.so')
        .remove_needed('libhwbinder.so')
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
    (
        'vendor/bin/teecd',
        'vendor/lib64/hw/gatekeeper.kirin710.so',
        'vendor/lib64/hw/vendor.huawei.hardware.hwdisplay.displayengine@1.2-impl.so',
        'vendor/lib64/libai_crypto.so',
        'vendor/lib64/libbalong-ril-1.so',
        'vendor/lib64/libbalong-ril-2.so',
        'vendor/lib64/libbalong-ril.so',
        'vendor/lib64/libfacsignedapi_share.so',
        'vendor/lib64/liboeminfo.so',
        'vendor/lib64/libsl_fp_nosec.so',
    ): blob_fixup()
        .replace_needed('libcrypto.so', 'libcrypto-v29.so'),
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
        .replace_needed('libui.so', 'libui-v29.so'),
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
    'vendor/lib/libstagefright_omx.so': blob_fixup()
        .remove_needed('libhidltransport.so')
        .replace_needed('libbinder.so', 'libbinder-v29.so')
        .replace_needed('libui.so', 'libui-v29.so'),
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
}  # fmt: skip


def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_vendor' if partition in ('vendor', 'odm') else None


def lib_fixup_v29_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}_v29' if partition == 'vendor' else None


lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (
        'activity_recognition.default',
        'android.hardware.audio.common-util',
        'android.hardware.audio.common@5.0-util',
        'android.hardware.audio.effect@5.0-impl',
        'android.hardware.audio@5.0-impl',
        'android.hardware.camera.provider@2.4-external',
        'android.hardware.camera.provider@2.4-impl',
        'android.hardware.camera.provider@2.4-legacy',
        'android.hardware.drm@1.2-service.widevine',
        'android.hardware.gatekeeper@1.0-impl',
        'android.hardware.gatekeeper@1.0-service',
        'android.hardware.graphics.allocator@2.0-impl',
        'android.hardware.graphics.allocator@2.0-service',
        'android.hardware.graphics.composer@2.2-service',
        'android.hardware.graphics.mapper@2.0-impl-2.1',
        'android.hardware.keymaster@3.0-impl',
        'android.hardware.keymaster@3.0-service',
        'android.hardware.media.omx@1.0-service',
        'android.hardware.soundtrigger@2.0-impl',
        'audio.primary.default',
        'audio.r_submix.default',
        'audio.usb.default',
        'camera.device@1.0-impl',
        'camera.device@3.2-impl',
        'camera.device@3.3-impl',
        'camera.device@3.4-external-impl',
        'camera.device@3.4-impl',
        'camera.device@3.5-external-impl',
        'camera.device@3.5-impl',
        'libOMX_Core',
        'libOpenCL',
        'libalsautils',
        'libeffects',
        'libeffectsconfig',
        'libhwc2on1adapter',
        'libhwc2onfbadapter',
        'libminijail',
        'libnbaio_mono',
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
        'android.hardware.audio.common@2.0',
        'android.hardware.audio.common@5.0',
        'android.hardware.audio.effect@5.0',
        'android.hardware.audio@5.0',
        'android.hardware.bluetooth.a2dp@1.0',
        'android.hardware.bluetooth.audio@2.0',
        'android.hardware.camera.device@1.0',
        'android.hardware.camera.device@3.2',
        'android.hardware.camera.device@3.3',
        'android.hardware.camera.device@3.4',
        'android.hardware.camera.device@3.5',
        'android.hardware.graphics.allocator@3.0',
        'android.hardware.graphics.bufferqueue@1.0',
        'android.hardware.media.omx@1.0',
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
        'libstagefright_omx',
        'libstagefright_omx_utils',
        'libstagefright_xmlparser',
        'libunwindstack',
    ): lib_fixup_v29_suffix,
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
