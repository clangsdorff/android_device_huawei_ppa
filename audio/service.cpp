// SPDX-FileCopyrightText: 2026 Langsdorff
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "audiohalservice"

#include <signal.h>

#include <binder/ProcessState.h>
#include <cutils/properties.h>
#include <hidl/HidlTransportSupport.h>
#include <hidl/LegacySupport.h>
#include <hwbinder/ProcessState.h>
#include <log/log.h>

using namespace android::hardware;
using android::OK;

int main() {
    signal(SIGPIPE, SIG_IGN);

    android::ProcessState::initWithDriver("/dev/vndbinder");
    android::ProcessState::self()->startThreadPool();

    const int32_t unset = -1;
    int32_t sizeKb = property_get_int32("persist.vendor.audio.service.hwbinder.size_kbyte", unset);
    if (sizeKb != unset) {
        ALOGD("Configuring hwbinder with mmap size %d KBytes", sizeKb);
        ProcessState::initWithMmapSize(static_cast<size_t>(sizeKb) * 1024);
    }
    configureRpcThreadpool(16, true /*callerWillJoin*/);

    LOG_ALWAYS_FATAL_IF(
            registerPassthroughServiceImplementation(
                    "android.hardware.audio@5.0::IDevicesFactory") != OK,
            "Could not register audio core API 5.0");
    LOG_ALWAYS_FATAL_IF(
            registerPassthroughServiceImplementation(
                    "android.hardware.audio.effect@5.0::IEffectsFactory") != OK,
            "Could not register audio effect API 5.0");

    if (property_get_bool("ro.odm.soundtrigger.disable", false)) {
        ALOGW("The project does not support soundtrigger and regists none");
    } else {
        ALOGW_IF(registerPassthroughServiceImplementation(
                         "android.hardware.soundtrigger@2.0::ISoundTriggerHw") != OK,
                 "Could not register soundtrigger API 2.0");
    }

    ALOGW_IF(registerPassthroughServiceImplementation(
                     "android.hardware.bluetooth.audio@2.0::IBluetoothAudioProvidersFactory") != OK,
             "Could not register Bluetooth audio API 2.0");

    ALOGE_IF(registerPassthroughServiceImplementation(
                     "vendor.huawei.hardware.audioremote@1.0::IAudioRemoteConnect") != OK,
             "Could not register audioremote API 1.0");

    joinRpcThreadpool();
    return 0;
}
