#pragma once

#include "SileadDevice.h"

#include <atomic>
#include <cstdint>
#include <functional>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

struct SileadGain {
    uint32_t v0c = 0x0000666c;
    uint32_t v20 = 0x00222244;
};

enum class CaptureStatus {
    Ok,
    NoFinger,
    Timeout,
    Canceled,
    SpiError,
};

/**
 * Hardware control for the Silead GSL6157B capacitive fingerprint sensor.
 * Uses kernel fast-path ioctls (SIL_IOC_EXEC_REGS / CAPTURE_FRAME / WAIT_IRQ)
 * and last-good-gain seeded 32x32 partial AGC prior to 36x160 full capture.
 */
class SileadSensor {
  public:
    static constexpr uint32_t kPartialWidth = 32;
    static constexpr uint32_t kPartialHeight = 32;
    static constexpr uint32_t kPartialLen = kPartialWidth * kPartialHeight;  // 1024 B

    static constexpr uint32_t kFullWidth = 36;
    static constexpr uint32_t kFullHeight = 160;
    static constexpr uint32_t kFullLen = kFullWidth * kFullHeight;  // 5760 B

    explicit SileadSensor(SileadDevice* device);

    bool initSensor();
    bool enterNormalMode();

    IrqWaitResult waitForFingerDown(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag);
    IrqWaitResult waitForFingerUp(uint32_t timeoutMs, const std::atomic<bool>& cancelFlag);
    void cancelPendingWait();
    bool isFingerPresent();

    using AgcCheckFn = std::function<bool(const uint8_t* frameBuf, bool isFull, uint32_t* ioV0c,
                                          uint32_t* ioV20, bool* outNeedMore, bool* outNoFinger)>;

    /**
     * Captures a 36x160 full frame using 2-phase AGC (32x32 partial followed by
     * 36x160 full fine-tune), matching libsl_fp_nosec.so's fp_impl_ci_adj_gain flow.
     */
    CaptureStatus captureWithFastAgc(uint8_t* fullOut5760, SileadGain* outUsedGain,
                                     const std::atomic<bool>& cancelFlag,
                                     const AgcCheckFn& algoAgc = {});

    void setLastGoodGain(const SileadGain& gain);
    void resetLastGoodGain();
    SileadGain lastGoodGain() const;

  private:
    SileadDevice* mDevice;
    std::atomic<uint32_t> mLastGoodV0c{0x0000666c};
    std::atomic<uint32_t> mLastGoodV20{0x00222244};
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
