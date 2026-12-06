/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SileadSensor"

#include "hw/SileadSensor.h"

#include <android-base/logging.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ios>
#include <iterator>
#include <time.h>
#include <unistd.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

// GSL6157B register tables verified from libsl_fp_nosec.so (cfg_gsl6157b)
constexpr sil_reg_pair kRegNormal[] = {
        {0x00000098, 0x20044710}, {0x000000e4, 0x00000005}, {0x000000e8, 0x00010043},
        {0xff010008, 0x00000039}, {0xff000038, 0x00000020}, {0xff000048, 0x00000223},
        {0xff00004c, 0x00000081}, {0xff000050, 0x0001e023}, {0xff000034, 0x00000070},
        {0xff08084c, 0x00000001}, {0xff080880, 0x20050000}, {0xff080870, 0x0081005d},
        {0xff08002c, 0x00000080}, {0xff080054, 0x000005a0}, {0xff080150, 0x009f0008},
        {0xff080154, 0x00000000}, {0xff08000c, 0x00006868}, {0xff000020, 0x00225555},
        {0xff080030, 0x003d0003}, {0xff08007c, 0x008000c0}, {0xff080000, 0x20226040},
};

constexpr sil_reg_pair kRegDownInt[] = {
        {0x000000bf, 0x00000000}, {0xff08084c, 0x00000000}, {0xff080034, 0x10001000},
        {0xff080038, 0x0f000020}, {0xff080124, 0x00000018}, {0xff080128, 0x80000000},
        {0xff08012c, 0x80000000}, {0xff080160, 0xa0010801}, {0xff010004, 0x00000900},
        {0xff000080, 0x00000701}, {0x00000090, 0x0000800b}, {0xff000020, 0x00229999},
        {0xff08000c, 0x00007575}, {0xff080850, 0x9e003c00}, {0xff080030, 0x011d0001},
};

// Restores the two kRegNormal registers altered by down/up-int without clobbering
// the capture window registers (so kernel mode_cur caching stays warm across presses).
constexpr sil_reg_pair kRegExitInt[] = {
        {0xff08084c, 0x00000001},
        {0xff080030, 0x003d0003},
};

// Matches cfg_gsl6157b: max_small=9 (cfg+0x1a8), max_full=5 (cfg+0x1a7)
constexpr uint32_t kMaxPartialAgcSteps = 9;
constexpr uint32_t kMaxFullAgcSteps = 5;
constexpr uint32_t kMaxPartialNoFingerSteps = 3;
constexpr uint32_t kFingerUpPollMs = 25;
// Slice length for idle down-int waits; the arm stays in place between slices.
constexpr uint32_t kIdleWaitSliceMs = 5000;
constexpr uint32_t kFingerUpLowSamples = 2;

constexpr int32_t kDirectMinMean = 72;
constexpr int32_t kDirectMaxMean = 184;
constexpr int32_t kDirectMinContrast = 14;
constexpr int32_t kDirectMinSpan = 60;
constexpr int32_t kDirectMaxClipPct = 20;
constexpr int32_t kFullRecaptureClipPct = 25;

struct FrameStats {
    int32_t mean = 0;
    int32_t contrast = 0;
    uint8_t minVal = 255;
    uint8_t maxVal = 0;
    int32_t darkPct = 0;
    int32_t brightPct = 0;

    int32_t span() const { return static_cast<int32_t>(maxVal) - static_cast<int32_t>(minVal); }
};

bool isDirectFrameUsable(const FrameStats& s) {
    return s.mean >= kDirectMinMean && s.mean <= kDirectMaxMean &&
           s.contrast >= kDirectMinContrast && s.span() >= kDirectMinSpan &&
           s.darkPct < kDirectMaxClipPct && s.brightPct < kDirectMaxClipPct;
}

bool isBlankAirFrame(const FrameStats& s) {
    return s.mean >= 242 && s.contrast < 6 && s.span() < 30;
}

class ScopedIrqDisable {
  public:
    explicit ScopedIrqDisable(SileadDevice* device) : mDevice(device) {}
    ~ScopedIrqDisable() {
        if (mDevice) {
            mDevice->disableIrq();
        }
    }

    ScopedIrqDisable(const ScopedIrqDisable&) = delete;
    ScopedIrqDisable& operator=(const ScopedIrqDisable&) = delete;

  private:
    SileadDevice* mDevice;
};

FrameStats computeFrameStats(const uint8_t* buf, uint32_t len) {
    uint64_t sum = 0;
    uint32_t darkCount = 0;
    uint32_t brightCount = 0;
    uint8_t minV = 255;
    uint8_t maxV = 0;
    for (uint32_t i = 0; i < len; ++i) {
        const uint8_t px = buf[i];
        sum += px;
        if (px <= 8) {
            ++darkCount;
        } else if (px >= 247) {
            ++brightCount;
        }
        minV = std::min(minV, px);
        maxV = std::max(maxV, px);
    }
    const int32_t mean = static_cast<int32_t>(sum / len);
    uint64_t devSum = 0;
    for (uint32_t i = 0; i < len; ++i) {
        devSum += static_cast<uint64_t>(std::abs(static_cast<int32_t>(buf[i]) - mean));
    }
    return FrameStats{mean,
                      static_cast<int32_t>(devSum / len),
                      minV,
                      maxV,
                      static_cast<int32_t>((darkCount * 100u) / len),
                      static_cast<int32_t>((brightCount * 100u) / len)};
}

uint32_t adjustV0cProportional(uint32_t v0c, int32_t mean) {
    // Reg 0xff08000c packs hi=0x66 and lo=DC offset (~14.6 gray levels per step at gain 0x44).
    constexpr int32_t kTargetMean = 128;
    const int32_t err = mean - kTargetMean;
    int32_t delta = err / 15;
    if (delta == 0 && std::abs(err) > 16) {
        delta = (err > 0) ? 1 : -1;
    }
    delta = std::clamp(delta, -6, 6);

    const int32_t hi = static_cast<int32_t>((v0c >> 8) & 0xffu);
    const int32_t lo = std::clamp(static_cast<int32_t>(v0c & 0xffu) + delta, 0x10, 0xe8);
    return static_cast<uint32_t>((hi << 8) | lo);
}

int64_t steadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
}

int64_t bootNowMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000 + ts.tv_nsec / 1000000;
}

CaptureStatus mapIoError(FrameIoStatus io) {
    return (io == FrameIoStatus::Timeout) ? CaptureStatus::Timeout : CaptureStatus::SpiError;
}

}  // namespace

SileadSensor::SileadSensor(SileadDevice* device) : mDevice(device) {}

bool SileadSensor::initSensor() {
    if (!mDevice || !mDevice->isOpen()) {
        return false;
    }
    if (!mDevice->hwReset(5)) {
        return false;
    }
    mInIntMode.store(false, std::memory_order_release);
    mLastWrittenV20.store(0, std::memory_order_release);
    if (!mDevice->execRegs(kRegNormal, static_cast<uint32_t>(std::size(kRegNormal)),
                           SIL_EXEC_F_INVAL_PAGE)) {
        return false;
    }
    mLastInitMs.store(bootNowMs(), std::memory_order_release);
    mNeedsInit.store(false, std::memory_order_release);
    return true;
}

bool SileadSensor::isSilentFor(int64_t silenceMs) const {
    const int64_t last = std::max(mLastInitMs.load(std::memory_order_acquire),
                                  mLastDownIrqMs.load(std::memory_order_acquire));
    return bootNowMs() - last >= silenceMs;
}

bool SileadSensor::initSensorIfStale(int64_t minIntervalMs) {
    // A reset re-baselines finger detect and the down IRQ can fire on a bare plate
    // shortly after, so keyguard's rapid auth restarts must not reset every time.
    if (!mNeedsInit.load(std::memory_order_acquire) &&
        bootNowMs() - mLastInitMs.load(std::memory_order_acquire) < minIntervalMs) {
        return true;
    }
    return initSensor();
}

bool SileadSensor::enterNormalMode() {
    if (!mDevice || !mDevice->isOpen()) {
        return false;
    }
    mLastWrittenV20.store(0, std::memory_order_release);
    if (!mDevice->execRegs(kRegNormal, static_cast<uint32_t>(std::size(kRegNormal)), 0)) {
        return false;
    }
    mInIntMode.store(false, std::memory_order_release);
    return true;
}

bool SileadSensor::exitIntModeIfNeeded() {
    if (!mInIntMode.load(std::memory_order_acquire)) {
        return true;
    }
    if (!mDevice || !mDevice->isOpen()) {
        return false;
    }
    if (!mDevice->execRegs(kRegExitInt, static_cast<uint32_t>(std::size(kRegExitInt)), 0)) {
        return false;
    }
    mInIntMode.store(false, std::memory_order_release);
    return true;
}

FrameIoStatus SileadSensor::captureSensorFrame(uint32_t mode, const SileadGain& gain, uint8_t* buf,
                                               uint32_t len) {
    // Skipping unchanged 0xff000020 avoids a page switch + register write per AGC step.
    const bool needV20 =
            (mLastWrittenV20.load(std::memory_order_acquire) != gain.v20) || (gain.v0c == 0);
    const uint32_t flags = needV20 ? SIL_CAP_F_SET_GAIN : 0u;
    const uint32_t v20 = needV20 ? gain.v20 : 0u;
    const FrameIoStatus io = mDevice->captureFrame(mode, gain.v0c, v20, flags, buf, len);
    mLastWrittenV20.store(io == FrameIoStatus::Ok ? gain.v20 : 0u, std::memory_order_release);
    return io;
}

IrqWaitResult SileadSensor::waitForIrqMode(const sil_reg_pair* regs, uint32_t regCount,
                                           uint32_t timeoutMs, const std::atomic<bool>& cancelFlag,
                                           bool* presentAtArm, int64_t idleSilenceMs) {
    if (presentAtArm) {
        *presentAtArm = false;
    }
    if (!mDevice || !mDevice->isOpen()) {
        return IrqWaitResult::Error;
    }
    if (cancelFlag.load(std::memory_order_acquire)) {
        return IrqWaitResult::Canceled;
    }
    mInIntMode.store(true, std::memory_order_release);
    mLastWrittenV20.store(0, std::memory_order_release);
    if (!mDevice->execRegs(regs, regCount, 0)) {
        return IrqWaitResult::Error;
    }
    if (!mDevice->enableIrq()) {
        return IrqWaitResult::Error;
    }
    ScopedIrqDisable irqGuard(mDevice);

    // Re-check cancelFlag because SIFP_IOC_ENABLE_IRQ clears kernel sil_wait_cancel.
    if (cancelFlag.load(std::memory_order_acquire)) {
        return IrqWaitResult::Canceled;
    }

    bool high = false;
    if (mDevice->getIrqStatus(&high) && high) {
        mLastDownIrqMs.store(bootNowMs(), std::memory_order_release);
        if (presentAtArm) {
            *presentAtArm = true;
        }
        return cancelFlag.load(std::memory_order_acquire) ? IrqWaitResult::Canceled
                                                          : IrqWaitResult::Irq;
    }

    const int64_t deadlineMs = timeoutMs ? (steadyNowMs() + timeoutMs) : 0;
    const bool idleWatch = deadlineMs == 0 && idleSilenceMs > 0;
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return IrqWaitResult::Canceled;
        }
        uint32_t sliceMs = idleWatch ? kIdleWaitSliceMs : 0;
        if (deadlineMs > 0) {
            const int64_t rem = deadlineMs - steadyNowMs();
            if (rem <= 0) {
                return IrqWaitResult::Timeout;
            }
            sliceMs = static_cast<uint32_t>(rem);
        }

        // flags 0 keeps an IRQ latched between slices, so slicing cannot drop a touch.
        const IrqWaitResult res = mDevice->waitIrq(sliceMs, 0);
        if (res == IrqWaitResult::Timeout && idleWatch) {
            if (mDevice->getIrqStatus(&high) && high) {
                mLastDownIrqMs.store(bootNowMs(), std::memory_order_release);
                return IrqWaitResult::Irq;
            }
            if (isSilentFor(idleSilenceMs)) {
                return IrqWaitResult::Timeout;
            }
            continue;
        }
        if (res == IrqWaitResult::Canceled) {
            if (cancelFlag.load(std::memory_order_acquire)) {
                return IrqWaitResult::Canceled;
            }
            continue;
        }
        if (res != IrqWaitResult::Irq) {
            return res;
        }

        // enable_irq can replay a stale edge latched while disabled; verify line is high.
        if (!mDevice->getIrqStatus(&high) || high) {
            mLastDownIrqMs.store(bootNowMs(), std::memory_order_release);
            return IrqWaitResult::Irq;
        }
    }
}

IrqWaitResult SileadSensor::waitForFingerDown(uint32_t timeoutMs,
                                              const std::atomic<bool>& cancelFlag,
                                              bool* presentAtArm, int64_t idleSilenceMs) {
    return waitForIrqMode(kRegDownInt, static_cast<uint32_t>(std::size(kRegDownInt)), timeoutMs,
                          cancelFlag, presentAtArm, idleSilenceMs);
}

IrqWaitResult SileadSensor::waitForFingerUp(uint32_t timeoutMs,
                                            const std::atomic<bool>& cancelFlag) {
    if (!mDevice || !mDevice->isOpen()) {
        return IrqWaitResult::Error;
    }
    // The up-int INT line stays asserted from the down event, so it returns at once while the
    // finger still rests. Re-arming down detect and sampling the level is reliable instead.
    const int64_t deadlineMs = bootNowMs() + timeoutMs;
    uint32_t lowStreak = 0;
    mInIntMode.store(true, std::memory_order_release);
    mLastWrittenV20.store(0, std::memory_order_release);
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return IrqWaitResult::Canceled;
        }
        if (!mDevice->execRegs(kRegDownInt, static_cast<uint32_t>(std::size(kRegDownInt)), 0)) {
            return IrqWaitResult::Error;
        }
        bool high = true;
        if (!mDevice->getIrqStatus(&high)) {
            return IrqWaitResult::Error;
        }
        lowStreak = high ? 0 : lowStreak + 1;
        if (lowStreak >= kFingerUpLowSamples) {
            return IrqWaitResult::Irq;
        }
        if (timeoutMs && bootNowMs() >= deadlineMs) {
            return IrqWaitResult::Timeout;
        }
        // IRQ is disabled here, so this only sleeps unless the wait gets canceled.
        const IrqWaitResult r = mDevice->waitIrq(kFingerUpPollMs, SIL_WAIT_F_CLEAR_IRQ);
        if (r == IrqWaitResult::Error) {
            return r;
        }
        if (r != IrqWaitResult::Timeout && !cancelFlag.load(std::memory_order_acquire)) {
            usleep(kFingerUpPollMs * 1000);
        }
    }
}

void SileadSensor::cancelPendingWait() {
    if (mDevice) {
        mDevice->cancelWait();
    }
}

bool SileadSensor::isFingerPresent() {
    bool high = false;
    return mDevice && mDevice->getIrqStatus(&high) && high;
}

SileadDevice::ScopedWakelock SileadSensor::acquireWakelock() {
    return SileadDevice::ScopedWakelock(mDevice);
}

CaptureStatus SileadSensor::runPartialAgcPhase(SileadGain* gain,
                                               const std::atomic<bool>& cancelFlag,
                                               const AgcEvaluator& evaluator) {
    std::array<uint8_t, kPartialLen> partialBuf{};
    bool sawFinger = false;

    for (uint32_t step = 0; step < kMaxPartialAgcSteps; ++step) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return CaptureStatus::Canceled;
        }
        const FrameIoStatus io =
                captureSensorFrame(SIL_CAP_MODE_PARTIAL, *gain, partialBuf.data(),
                                   static_cast<uint32_t>(partialBuf.size()));
        if (io != FrameIoStatus::Ok) {
            return mapIoError(io);
        }

        const FrameStats stats = computeFrameStats(partialBuf.data(), kPartialLen);
        if (sawFinger && isBlankAirFrame(stats)) {
            return CaptureStatus::NoFinger;
        }

        const SileadGain prev = *gain;
        const AgcOutcome outcome =
                evaluator ? evaluator(partialBuf.data(), /*isFull=*/false, gain) : AgcOutcome{};

        if (outcome.valid) {
            // Down IRQ fires on finger approach before ridges contact the plate.
            if (outcome.noFinger) {
                if (sawFinger || step + 1 >= kMaxPartialNoFingerSteps) {
                    return CaptureStatus::NoFinger;
                }
                continue;
            }
            if (!isBlankAirFrame(stats)) {
                sawFinger = true;
            }
            if (!outcome.needMore) {
                return CaptureStatus::Ok;
            }
            if (*gain == prev) {
                gain->v0c = adjustV0cProportional(gain->v0c, stats.mean);
            }
        } else {
            if (stats.mean >= 92 && stats.mean <= 164 && stats.contrast >= 3 &&
                stats.span() >= 12) {
                return CaptureStatus::Ok;
            }
            if (step >= 1 && stats.span() < 6 && (stats.mean < 8 || stats.mean > 247)) {
                return CaptureStatus::NoFinger;
            }
            if (!isBlankAirFrame(stats)) {
                sawFinger = true;
            }
            gain->v0c = adjustV0cProportional(gain->v0c, stats.mean);
        }
    }
    return CaptureStatus::Ok;
}

CaptureStatus SileadSensor::runFullAgcPhase(uint8_t* fullOut5760, SileadGain* gain,
                                            const std::atomic<bool>& cancelFlag,
                                            const AgcEvaluator& evaluator) {
    FrameStats lastStats{};
    for (uint32_t step = 0; step < kMaxFullAgcSteps; ++step) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return CaptureStatus::Canceled;
        }
        const FrameIoStatus io = captureSensorFrame(SIL_CAP_MODE_FULL, *gain, fullOut5760, kFullLen);
        if (io != FrameIoStatus::Ok) {
            return mapIoError(io);
        }
        lastStats = computeFrameStats(fullOut5760, kFullLen);
        if (step >= 1 && isBlankAirFrame(lastStats)) {
            return CaptureStatus::NoFinger;
        }
        if (!evaluator) {
            return CaptureStatus::Ok;
        }

        const SileadGain prev = *gain;
        const AgcOutcome outcome = evaluator(fullOut5760, /*isFull=*/true, gain);
        if (!outcome.valid) {
            return CaptureStatus::Ok;
        }
        if (outcome.noFinger) {
            return CaptureStatus::NoFinger;
        }
        if (!outcome.needMore) {
            // FineTune enforces output at large_count=1 even if it just shifted DC sharply
            // on a clipped frame; take one clean shot at the converged gain.
            const int32_t oldLo = static_cast<int32_t>(prev.v0c & 0xffu);
            const int32_t newLo = static_cast<int32_t>(gain->v0c & 0xffu);
            const bool gainShifted = (gain->v20 != prev.v20) || (std::abs(newLo - oldLo) >= 2);
            const bool poorlyExposed =
                    lastStats.mean < kDirectMinMean || lastStats.mean > kDirectMaxMean ||
                    lastStats.darkPct >= kFullRecaptureClipPct ||
                    lastStats.brightPct >= kFullRecaptureClipPct;
            if (step == 0 && gainShifted && poorlyExposed &&
                !cancelFlag.load(std::memory_order_acquire)) {
                const FrameIoStatus retryIo =
                        captureSensorFrame(SIL_CAP_MODE_FULL, *gain, fullOut5760, kFullLen);
                if (retryIo != FrameIoStatus::Ok) {
                    return mapIoError(retryIo);
                }
                lastStats = computeFrameStats(fullOut5760, kFullLen);
                if (isBlankAirFrame(lastStats)) {
                    return CaptureStatus::NoFinger;
                }
            }
            return CaptureStatus::Ok;
        }
        if (*gain == prev) {
            gain->v0c = adjustV0cProportional(gain->v0c, lastStats.mean);
        }
    }

    if (lastStats.contrast < 5 || lastStats.span() < 20 || lastStats.mean < 15 ||
        lastStats.mean > 240) {
        return CaptureStatus::NoFinger;
    }
    return CaptureStatus::Ok;
}

CaptureStatus SileadSensor::captureWithFastAgc(uint8_t* fullOut5760, SileadGain* outUsedGain,
                                               const std::atomic<bool>& cancelFlag,
                                               const AgcEvaluator& evaluator, bool tryDirectFull,
                                               bool* outUsedAgc) {
    if (outUsedAgc) {
        *outUsedAgc = false;
    }
    if (!mDevice || !mDevice->isOpen() || !fullOut5760) {
        return CaptureStatus::SpiError;
    }
    if (cancelFlag.load(std::memory_order_acquire)) {
        return CaptureStatus::Canceled;
    }
    if (!exitIntModeIfNeeded()) {
        return CaptureStatus::SpiError;
    }

    SileadGain gain = lastGoodGain();
    if (tryDirectFull) {
        const FrameIoStatus io = captureSensorFrame(SIL_CAP_MODE_FULL, gain, fullOut5760, kFullLen);
        if (io != FrameIoStatus::Ok) {
            return mapIoError(io);
        }
        const FrameStats directStats = computeFrameStats(fullOut5760, kFullLen);
        if (isDirectFrameUsable(directStats)) {
            if (outUsedGain) {
                *outUsedGain = gain;
            }
            return CaptureStatus::Ok;
        }
        if (directStats.mean < kDirectMinMean ||
            (directStats.mean > kDirectMaxMean && !isBlankAirFrame(directStats))) {
            gain.v0c = adjustV0cProportional(gain.v0c, directStats.mean);
        }
    }

    if (outUsedAgc) {
        *outUsedAgc = true;
    }

    CaptureStatus st = runPartialAgcPhase(&gain, cancelFlag, evaluator);
    if (st != CaptureStatus::Ok) {
        return st;
    }

    st = runFullAgcPhase(fullOut5760, &gain, cancelFlag, evaluator);
    if (st != CaptureStatus::Ok) {
        return st;
    }

    const FrameStats fullStats = computeFrameStats(fullOut5760, kFullLen);
    if (fullStats.contrast < 4 || fullStats.span() < 16) {
        LOG(INFO) << "full frame low contrast: v0c=0x" << std::hex << gain.v0c << " v20=0x"
                  << gain.v20 << std::dec << " mean=" << fullStats.mean
                  << " min=" << static_cast<int>(fullStats.minVal)
                  << " max=" << static_cast<int>(fullStats.maxVal) << " dev=" << fullStats.contrast;
        return CaptureStatus::NoFinger;
    }

    if (outUsedGain) {
        *outUsedGain = gain;
    }
    return CaptureStatus::Ok;
}

void SileadSensor::setLastGoodGain(const SileadGain& gain) {
    std::lock_guard<std::mutex> lock(mGainMutex);
    mLastGoodGain = gain;
}

void SileadSensor::resetLastGoodGain() {
    std::lock_guard<std::mutex> lock(mGainMutex);
    mLastGoodGain = SileadGain{};
}

SileadGain SileadSensor::lastGoodGain() const {
    std::lock_guard<std::mutex> lock(mGainMutex);
    return mLastGoodGain;
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
