/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <thread>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

// The sensor sits on the power key, so the finger that presses it to turn the
// screen off lands on the sensor too. Tracks those presses so they can be ignored.
class PowerKeyMonitor {
  public:
    PowerKeyMonitor() = default;
    ~PowerKeyMonitor();

    PowerKeyMonitor(const PowerKeyMonitor&) = delete;
    PowerKeyMonitor& operator=(const PowerKeyMonitor&) = delete;

    void start();
    void stop();

    // True while a power press that started with the screen on is held, or shortly after release.
    bool isScreenOffPressActive(int64_t nowMs) const;
    // True if such a press happened within windowMs, regardless of release.
    bool hadScreenOffPressWithin(int64_t nowMs, int64_t windowMs) const;

  private:
    void loop();
    int openPowerKeyDevice();
    static bool isScreenOn();

    std::thread mThread;
    int mStopPipe[2] = {-1, -1};
    std::atomic<bool> mKeyHeld{false};
    std::atomic<bool> mScreenOnAtDown{false};
    std::atomic<int64_t> mLastDownMs{0};
    std::atomic<int64_t> mLastUpMs{0};
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
