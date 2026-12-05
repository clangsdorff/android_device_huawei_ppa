/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "algo/SileadAlgo.h"
#include "hw/PowerKeyMonitor.h"
#include "hw/SileadDevice.h"
#include "hw/SileadSensor.h"
#include "session/Session.h"

#include <aidl/android/hardware/biometrics/fingerprint/BnFingerprint.h>
#include <memory>
#include <mutex>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint {

class Fingerprint : public BnFingerprint {
  public:
    static constexpr int32_t kSensorId = 0;

    Fingerprint();
    ~Fingerprint() override;

    ndk::ScopedAStatus getSensorProps(std::vector<SensorProps>* out) override;

    ndk::ScopedAStatus createSession(int32_t sensorId, int32_t userId,
                                     const std::shared_ptr<ISessionCallback>& cb,
                                     std::shared_ptr<ISession>* out) override;

    bool isReady() const { return mHardwareReady; }

  private:
    std::unique_ptr<ppa::SileadDevice> mDevice;
    std::unique_ptr<ppa::SileadSensor> mSensor;
    std::unique_ptr<ppa::SileadAlgo> mAlgo;
    std::unique_ptr<ppa::PowerKeyMonitor> mPowerKeys;
    bool mHardwareReady = false;

    std::mutex mSessionMutex;
    std::shared_ptr<Session> mSession;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint
