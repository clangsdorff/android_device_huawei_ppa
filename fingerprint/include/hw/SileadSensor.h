#pragma once

#include "hw/SileadDevice.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>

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

class SileadSensor {
  public:
    static constexpr uint32_t kPartialWidth = 32;
    static constexpr uint32_t kPartialHeight = 32;
    static constexpr uint32_t kPartialLen = kPartialWidth * kPartialHeight;

    static constexpr uint32_t kFullWidth = 36;
    static constexpr uint32_t kFullHeight = 160;
    static constexpr uint32_t kFullLen = kFullWidth * kFullHeight;

    explicit SileadSensor(SileadDevice* device);

    bool initSensor();
    bool enterNormalMode();

    IrqWaitResult waitForFingerDown(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag);
    IrqWaitResult waitForFingerUp(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag);
    void cancelPendingWait();
    bool isFingerPresent();

    SileadDevice::ScopedWakelock acquireWakelock();

    CaptureStatus captureWithFastAgc(uint8_t* fullOut5760, SileadGain* outUsedGain,
                                     const std::atomic<bool>& cancelFlag,
                                     const AgcEvaluator& evaluator = {},
                                     bool tryDirectFull = false);

    void setLastGoodGain(const SileadGain& gain);
    void resetLastGoodGain();
    SileadGain lastGoodGain() const;

  private:
    bool exitIntModeIfNeeded();
    IrqWaitResult waitForIrqMode(const sil_reg_pair* regs, uint32_t regCount, uint32_t timeoutMs,
                                 const std::atomic<bool>& cancelFlag);
    CaptureStatus runPartialAgcPhase(SileadGain* gain, const std::atomic<bool>& cancelFlag,
                                     const AgcEvaluator& evaluator);
    CaptureStatus runFullAgcPhase(uint8_t* fullOut5760, SileadGain* gain,
                                  const std::atomic<bool>& cancelFlag,
                                  const AgcEvaluator& evaluator);

    SileadDevice* mDevice;
    std::atomic<bool> mInIntMode{false};
    mutable std::mutex mGainMutex;
    SileadGain mLastGoodGain;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
