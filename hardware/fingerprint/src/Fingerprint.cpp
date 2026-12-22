/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "FingerprintHal"

#include "Fingerprint.h"

#include <android-base/logging.h>

namespace aidl::android::hardware::biometrics::fingerprint {

Fingerprint::Fingerprint() {
    mDevice = std::make_unique<ppa::SileadDevice>();
    mSensor = std::make_unique<ppa::SileadSensor>(mDevice.get());
    mAlgo = std::make_unique<ppa::SileadAlgo>();
    mPowerKeys = std::make_unique<ppa::PowerKeyMonitor>();

    if (!mDevice->openAndInit()) {
        LOG(ERROR) << "Failed to open/init /dev/fingerprint";
        return;
    }
    if (!mSensor->initSensor()) {
        LOG(ERROR) << "Failed to initialize GSL6157B sensor";
        return;
    }
    if (!mAlgo->init()) {
        LOG(ERROR) << "Failed to initialize Silead algo library";
        return;
    }

    mPowerKeys->start();
    mHardwareReady = true;
    LOG(INFO) << "Silead GSL6157B Fingerprint HAL initialized";
}

Fingerprint::~Fingerprint() {
    {
        std::lock_guard<std::mutex> lock(mSessionMutex);
        if (mSession) {
            mSession->closeAndWait();
            mSession.reset();
        }
    }
    if (mPowerKeys) {
        mPowerKeys->stop();
    }
    if (mAlgo) {
        mAlgo->deinit();
    }
    if (mDevice) {
        mDevice->closeDevice();
    }
}

ndk::ScopedAStatus Fingerprint::getSensorProps(std::vector<SensorProps>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    common::ComponentInfo hwComp;
    hwComp.componentId = "fingerprintSensor";
    hwComp.hardwareVersion = "Silead/GSL6157B";
    hwComp.firmwareVersion = "1.0";
    hwComp.serialNumber = "00000001";
    hwComp.softwareVersion = "";

    common::ComponentInfo swComp;
    swComp.componentId = "matchingAlgorithm";
    swComp.hardwareVersion = "";
    swComp.firmwareVersion = "";
    swComp.serialNumber = "";
    swComp.softwareVersion = "libsl_fp_nosec";

    common::CommonProps commonProps;
    commonProps.sensorId = kSensorId;
    // Advertise STRONG so BIOMETRIC_STRONG prompts (e.g. Google) offer fingerprint instead of PIN.
    commonProps.sensorStrength = common::SensorStrength::STRONG;
    commonProps.maxEnrollmentsPerUser = ppa::OperationRunner::kMaxEnrollments;
    commonProps.componentInfo = {hwComp, swComp};

    SensorLocation loc;
    loc.displayId = 0;
    loc.sensorLocationX = 1080;
    loc.sensorLocationY = 960;
    loc.sensorRadius = 80;
    loc.display = "";
    loc.sensorShape = SensorShape::CIRCLE;

    SensorProps props;
    props.commonProps = commonProps;
    props.sensorType = FingerprintSensorType::POWER_BUTTON;
    props.sensorLocations = {loc};
    props.supportsNavigationGestures = false;
    props.supportsDetectInteraction = true;
    props.halHandlesDisplayTouches = false;
    props.halControlsIllumination = false;
    props.touchDetectionParameters = std::nullopt;

    *out = {props};
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Fingerprint::createSession(int32_t sensorId, int32_t userId,
                                              const std::shared_ptr<ISessionCallback>& cb,
                                              std::shared_ptr<ISession>* out) {
    if (!cb || !out || sensorId != kSensorId) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    if (!mHardwareReady) {
        return ndk::ScopedAStatus::fromServiceSpecificError(
                static_cast<int32_t>(Error::HW_UNAVAILABLE));
    }

    std::lock_guard<std::mutex> lock(mSessionMutex);
    if (mSession) {
        if (!mSession->isClosed()) {
            LOG(WARNING) << "createSession called while prior session still open; closing prior";
        }
        // Drain prior session worker before handing shared sensor/algo to the new session.
        mSession->closeAndWait();
        mSession.reset();
    }

    mSession = ndk::SharedRefBase::make<Session>(sensorId, userId, cb, mSensor.get(), mAlgo.get(),
                                                 mPowerKeys.get());
    mSession->linkToDeath(cb->asBinder().get());
    *out = mSession;

    LOG(INFO) << "createSession(sensorId=" << sensorId << ", userId=" << userId << ")";
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::biometrics::fingerprint
