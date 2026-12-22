/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "hw/SileadDevice.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

struct SileadGain {
    static constexpr uint32_t kDefaultV0c = 0x0000666cu;
    static constexpr uint32_t kDefaultV20 = 0x00222244u;

    uint32_t v0c = kDefaultV0c;
    uint32_t v20 = kDefaultV20;

    bool operator==(const SileadGain& other) const {
        return v0c == other.v0c && v20 == other.v20;
    }
    bool operator!=(const SileadGain& other) const { return !(*this == other); }
};

enum class CaptureStatus {
    Ok,
    NoFinger,
    Timeout,
    Canceled,
    SpiError,
};

struct AgcOutcome {
    bool valid = false;
    bool needMore = false;
    bool noFinger = false;
};

using AgcEvaluator = std::function<AgcOutcome(const uint8_t* frameBuf, bool isFull, SileadGain* gain)>;

// Called between the slices of a long wait; returns when it wants to run again, if at all.
using IdleHook = std::function<std::optional<std::chrono::milliseconds>()>;

class SileadSensor {
  public:
    static constexpr uint32_t kPartialWidth = 32;
    static constexpr uint32_t kPartialHeight = 32;
    static constexpr uint32_t kPartialLen = kPartialWidth * kPartialHeight;

    static constexpr uint32_t kFullWidth = 36;
    static constexpr uint32_t kFullHeight = 160;
    static constexpr uint32_t kFullLen = kFullWidth * kFullHeight;

    // At 25 ms a finger still resting on the plate was reported as lifted.
    static constexpr uint32_t kFingerUpPollMs = 50;

    explicit SileadSensor(SileadDevice* device);

    bool initSensor();
    // Re-runs initSensor() on the first call and then at most once per minIntervalMs.
    bool initSensorIfStale(int64_t minIntervalMs);
    // True when neither an init nor a down IRQ happened within silenceMs.
    bool isSilentFor(int64_t silenceMs) const;
    bool initializedWithin(int64_t windowMs) const;
    // The next waitForFingerDown() re-initializes the sensor before arming.
    void markNeedsInit() { mNeedsInit.store(true, std::memory_order_release); }
    bool enterNormalMode();

    // With timeoutMs == 0 and idleSilenceMs > 0 the wait returns Timeout once the sensor has
    // been silent for idleSilenceMs, so the caller can re-initialize it. Releases awake only
    // while the down IRQ is armed.
    IrqWaitResult waitForFingerDown(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag,
                                    SileadDevice::ScopedWakelock* awake,
                                    bool* presentAtArm = nullptr, int64_t idleSilenceMs = 0,
                                    const IdleHook& onIdle = {});
    IrqWaitResult waitForFingerUp(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag,
                                  uint32_t pollMs = kFingerUpPollMs);
    void cancelPendingWait();
    bool isFingerPresent();

    SileadDevice::ScopedWakelock acquireWakelock();

    CaptureStatus captureWithFastAgc(uint8_t* fullOut5760, SileadGain* outUsedGain,
                                     const std::atomic<bool>& cancelFlag,
                                     const AgcEvaluator& evaluator = {},
                                     bool tryDirectFull = false, bool* outUsedAgc = nullptr,
                                     const SileadGain* seedGain = nullptr);

    void setLastGoodGain(const SileadGain& gain);
    void resetLastGoodGain();
    SileadGain lastGoodGain() const;

  private:
    bool resetSensor();
    bool exitIntModeIfNeeded();
    FrameIoStatus captureSensorFrame(uint32_t mode, const SileadGain& gain, uint8_t* buf,
                                     uint32_t len);
    IrqWaitResult waitForIrqMode(const sil_reg_pair* regs, uint32_t regCount, uint32_t timeoutMs,
                                 const std::atomic<bool>& cancelFlag,
                                 SileadDevice::ScopedWakelock* awake, bool* presentAtArm,
                                 int64_t idleSilenceMs, const IdleHook& onIdle);
    CaptureStatus runPartialAgcPhase(SileadGain* gain, const std::atomic<bool>& cancelFlag,
                                     const AgcEvaluator& evaluator);
    CaptureStatus runFullAgcPhase(uint8_t* fullOut5760, SileadGain* gain,
                                  const std::atomic<bool>& cancelFlag,
                                  const AgcEvaluator& evaluator);

    SileadDevice* mDevice;
    std::atomic<bool> mInIntMode{false};
    std::atomic<bool> mNeedsInit{true};
    std::atomic<int64_t> mLastInitMs{0};
    std::atomic<int64_t> mLastDownIrqMs{0};
    mutable std::mutex mGainMutex;
    SileadGain mLastGoodGain;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
