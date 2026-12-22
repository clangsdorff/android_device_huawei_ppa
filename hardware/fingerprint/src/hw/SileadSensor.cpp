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

// Tighter cap than cfg_gsl6157b defaults (9/5) to bound IOMCU SPI AGC latency.
constexpr uint32_t kMaxPartialAgcSteps = 5;
constexpr uint32_t kMaxFullAgcSteps = 3;
constexpr uint32_t kMaxPartialNoFingerSteps = 3;
// Slice length for idle down-int waits; the arm stays in place between slices.
constexpr uint32_t kIdleWaitSliceMs = 5000;
constexpr uint32_t kFingerUpLowSamples = 2;
// A resting finger raises the down IRQ within this time after arming, not at the arm itself.
constexpr int64_t kPresentAtArmMs = 100;

constexpr int32_t kMaxV0cCorrection = 6;
constexpr int32_t kDirectMinMean = 72;
constexpr int32_t kDirectMaxMean = 184;
constexpr int32_t kGoodMinMean = 92;
constexpr int32_t kGoodMaxMean = 164;
constexpr int32_t kDirectMinContrast = 14;
constexpr int32_t kDirectMinSpan = 60;
constexpr int32_t kDirectMaxClipPct = 20;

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

// Inside this band AGC has nothing left to correct.
bool isWellExposed(const FrameStats& s) {
    return isDirectFrameUsable(s) && s.mean >= kGoodMinMean && s.mean <= kGoodMaxMean;
}

bool isBlankAirFrame(const FrameStats& s) {
    return s.mean >= 242 && s.contrast < 6 && s.span() < 30;
}

// With the down IRQ disarmed no touch can wake a suspended AP, so take the wakelock back first.
class ScopedDisarm {
  public:
    ScopedDisarm(SileadDevice* device, SileadDevice::ScopedWakelock* awake)
        : mDevice(device), mAwake(awake) {}
    ~ScopedDisarm() {
        mAwake->hold();
        mDevice->disableIrq();
        // A handler that was still running put its 1 s timeout on the wakelock.
        mAwake->hold();
    }

    ScopedDisarm(const ScopedDisarm&) = delete;
    ScopedDisarm& operator=(const ScopedDisarm&) = delete;

  private:
    SileadDevice* mDevice;
    SileadDevice::ScopedWakelock* mAwake;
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

int32_t v0cDistance(const SileadGain& a, const SileadGain& b) {
    return static_cast<int32_t>(a.v0c) - static_cast<int32_t>(b.v0c);
}

uint32_t adjustV0cProportional(uint32_t v0c, int32_t mean) {
    // Reg 0xff08000c packs hi=0x66 and lo=DC offset (~14.6 gray levels per step at gain 0x44).
    constexpr int32_t kTargetMean = 128;
    const int32_t err = mean - kTargetMean;
    int32_t delta = err / 15;
    if (delta == 0 && std::abs(err) > 16) {
        delta = (err > 0) ? 1 : -1;
    }
    delta = std::clamp(delta, -kMaxV0cCorrection, kMaxV0cCorrection);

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

CaptureStatus checkFullFrame(const FrameStats& s, const SileadGain& gain) {
    if (s.contrast >= 4 && s.span() >= 16) {
        return CaptureStatus::Ok;
    }
    LOG(INFO) << "full frame low contrast: v0c=0x" << std::hex << gain.v0c << " v20=0x" << gain.v20
              << std::dec << " mean=" << s.mean << " min=" << static_cast<int>(s.minVal)
              << " max=" << static_cast<int>(s.maxVal) << " dev=" << s.contrast;
    return CaptureStatus::NoFinger;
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
    if (resetSensor()) {
        return true;
    }
    LOG(WARNING) << "sensor reset failed, power cycling";
    return mDevice->powerCycle() && resetSensor();
}

bool SileadSensor::resetSensor() {
    if (!mDevice->hwReset(5)) {
        return false;
    }
    mInIntMode.store(false, std::memory_order_release);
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

bool SileadSensor::initializedWithin(int64_t windowMs) const {
    return bootNowMs() - mLastInitMs.load(std::memory_order_acquire) < windowMs;
}

bool SileadSensor::initSensorIfStale(int64_t minIntervalMs) {
    // A reset re-baselines finger detect and the down IRQ can fire on a bare plate
    // shortly after, so keyguard's rapid auth restarts must not reset every time.
    if (!mNeedsInit.load(std::memory_order_acquire) && !isSilentFor(minIntervalMs)) {
        return true;
    }
    return initSensor();
}

bool SileadSensor::exitIntModeIfNeeded() {
    if (!mInIntMode.load(std::memory_order_acquire)) {
        return true;
    }
    if (!mDevice->execRegs(kRegExitInt, static_cast<uint32_t>(std::size(kRegExitInt)), 0)) {
        return false;
    }
    mInIntMode.store(false, std::memory_order_release);
    return true;
}

FrameIoStatus SileadSensor::captureSensorFrame(uint32_t mode, const SileadGain& gain, uint8_t* buf,
                                               uint32_t len) {
    // Always write 0xff000020 + 0xff08000c before trigger; skipping v20 stalls 0xbf ready.
    FrameIoStatus io = mDevice->captureFrame(mode, gain.v0c, gain.v20, SIL_CAP_F_SET_GAIN, buf, len);
    if (io == FrameIoStatus::Timeout) {
        // A stalled sensor may still deliver a late frame but then stops raising down IRQs,
        // so reset it instead of only rewriting the capture window.
        LOG(WARNING) << "capture timeout (mode=" << mode << " v0c=0x" << std::hex << gain.v0c
                     << std::dec << "), resetting sensor";
        if (initSensor()) {
            io = mDevice->captureFrame(mode, gain.v0c, gain.v20,
                                       SIL_CAP_F_SET_GAIN | SIL_CAP_F_FORCE_MODE, buf, len);
        }
    }
    if (io != FrameIoStatus::Ok) {
        markNeedsInit();
    }
    return io;
}

bool SileadSensor::ensureReady() {
    return mDevice && mDevice->isOpen() &&
           (!mNeedsInit.load(std::memory_order_acquire) || initSensor());
}

IrqWaitResult SileadSensor::waitForFingerDown(uint32_t timeoutMs,
                                              const std::atomic<bool>& cancelFlag,
                                              SileadDevice::ScopedWakelock* awake,
                                              bool* presentAtArm, int64_t idleSilenceMs,
                                              const IdleHook& onIdle) {
    if (presentAtArm) {
        *presentAtArm = false;
    }
    if (cancelFlag.load(std::memory_order_acquire)) {
        return IrqWaitResult::Canceled;
    }
    if (!ensureReady() || !armDownDetect() || !mDevice->enableIrq()) {
        return IrqWaitResult::Error;
    }
    ScopedDisarm disarm(mDevice, awake);
    const int64_t armedMs = bootNowMs();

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

    awake->release();
    const int64_t deadlineMs = timeoutMs ? (steadyNowMs() + timeoutMs) : 0;
    const bool idleWatch = deadlineMs == 0 && idleSilenceMs > 0;
    uint32_t idleSliceMs = kIdleWaitSliceMs;
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return IrqWaitResult::Canceled;
        }
        uint32_t sliceMs = idleWatch ? idleSliceMs : 0;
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
            const auto next = onIdle ? onIdle() : std::nullopt;
            idleSliceMs = next ? std::clamp(static_cast<uint32_t>(next->count()), 1u,
                                            kIdleWaitSliceMs)
                               : kIdleWaitSliceMs;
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
            const int64_t nowMs = bootNowMs();
            mLastDownIrqMs.store(nowMs, std::memory_order_release);
            if (presentAtArm) {
                *presentAtArm = nowMs - armedMs < kPresentAtArmMs;
            }
            return IrqWaitResult::Irq;
        }
    }
}

bool SileadSensor::armDownDetect() {
    mInIntMode.store(true, std::memory_order_release);
    return mDevice->execRegs(kRegDownInt, static_cast<uint32_t>(std::size(kRegDownInt)), 0);
}

IrqWaitResult SileadSensor::waitForFingerUp(uint32_t timeoutMs,
                                            const std::atomic<bool>& cancelFlag,
                                            uint32_t pollMs) {
    if (!ensureReady()) {
        return IrqWaitResult::Error;
    }
    // The up-int INT line stays asserted from the down event, so it returns at once while the
    // finger still rests. Arm down detect and sample the level instead; re-arm only to clear a
    // latched high, since every arm restarts detection.
    const int64_t deadlineMs = bootNowMs() + timeoutMs;
    uint32_t lowStreak = 0;
    bool arm = true;
    for (;;) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return IrqWaitResult::Canceled;
        }
        if (arm && !armDownDetect()) {
            return IrqWaitResult::Error;
        }
        // IRQ is disabled here, so this only sleeps unless the wait gets canceled.
        const uint32_t waitMs = arm ? pollMs : kFingerUpPollMs;
        const IrqWaitResult r = mDevice->waitIrq(waitMs, SIL_WAIT_F_CLEAR_IRQ);
        if (r == IrqWaitResult::Error) {
            return r;
        }
        if (r != IrqWaitResult::Timeout && !cancelFlag.load(std::memory_order_acquire)) {
            usleep(waitMs * 1000);
        }
        if (cancelFlag.load(std::memory_order_acquire)) {
            return IrqWaitResult::Canceled;
        }
        bool high = true;
        if (!mDevice->getIrqStatus(&high)) {
            return IrqWaitResult::Error;
        }
        arm = high;
        lowStreak = high ? 0 : lowStreak + 1;
        if (lowStreak >= kFingerUpLowSamples) {
            return IrqWaitResult::Irq;
        }
        if (timeoutMs && bootNowMs() >= deadlineMs) {
            return IrqWaitResult::Timeout;
        }
    }
}

void SileadSensor::cancelPendingWait() {
    if (mDevice) {
        mDevice->cancelWait();
    }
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
        const AgcOutcome outcome = evaluator(partialBuf.data(), /*isFull=*/false, gain);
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
    }
    return CaptureStatus::Ok;
}

CaptureStatus SileadSensor::runFullAgcPhase(uint8_t* fullOut5760, SileadGain* gain,
                                            const std::atomic<bool>& cancelFlag,
                                            const AgcEvaluator& evaluator) {
    FrameStats stats{};
    for (uint32_t step = 0; step < kMaxFullAgcSteps; ++step) {
        if (cancelFlag.load(std::memory_order_acquire)) {
            return CaptureStatus::Canceled;
        }
        const FrameIoStatus io = captureSensorFrame(SIL_CAP_MODE_FULL, *gain, fullOut5760, kFullLen);
        if (io != FrameIoStatus::Ok) {
            return mapIoError(io);
        }
        stats = computeFrameStats(fullOut5760, kFullLen);
        if (step >= 1 && isBlankAirFrame(stats)) {
            return CaptureStatus::NoFinger;
        }
        const SileadGain prev = *gain;
        const AgcOutcome outcome = evaluator(fullOut5760, /*isFull=*/true, gain);
        if (outcome.noFinger) {
            return CaptureStatus::NoFinger;
        }
        if (!outcome.needMore) {
            return checkFullFrame(stats, prev);
        }
        if (*gain == prev) {
            gain->v0c = adjustV0cProportional(gain->v0c, stats.mean);
        }
    }

    if (stats.contrast < 5 || stats.span() < 20 || stats.mean < 15 || stats.mean > 240) {
        return CaptureStatus::NoFinger;
    }
    return checkFullFrame(stats, *gain);
}

CaptureResult SileadSensor::captureWithFastAgc(uint8_t* fullOut5760,
                                               const std::atomic<bool>& cancelFlag,
                                               const AgcEvaluator& evaluator, bool tryDirectFull,
                                               const SileadGain* seedGain) {
    CaptureResult res;
    if (cancelFlag.load(std::memory_order_acquire)) {
        res.status = CaptureStatus::Canceled;
        return res;
    }
    if (!fullOut5760 || !ensureReady() || !exitIntModeIfNeeded()) {
        return res;
    }

    res.gain = seedGain ? *seedGain : lastGoodGain();
    if (tryDirectFull) {
        const FrameIoStatus io =
                captureSensorFrame(SIL_CAP_MODE_FULL, res.gain, fullOut5760, kFullLen);
        if (io != FrameIoStatus::Ok) {
            res.status = mapIoError(io);
            return res;
        }
        const FrameStats stats = computeFrameStats(fullOut5760, kFullLen);
        if (isDirectFrameUsable(stats)) {
            res.status = CaptureStatus::Ok;
            res.wellExposed = isWellExposed(stats);
            return res;
        }
        if (stats.mean < kDirectMinMean ||
            (stats.mean > kDirectMaxMean && !isBlankAirFrame(stats))) {
            res.gain = correctStartGain(res.gain, stats.mean);
        }
    }

    res.usedAgc = true;
    res.status = runPartialAgcPhase(&res.gain, cancelFlag, evaluator);
    if (res.status == CaptureStatus::Ok) {
        res.status = runFullAgcPhase(fullOut5760, &res.gain, cancelFlag, evaluator);
    }
    return res;
}

SileadGain SileadSensor::correctStartGain(const SileadGain& gain, int32_t mean) const {
    SileadGain corrected = gain;
    corrected.v0c = adjustV0cProportional(gain.v0c, mean);
    std::lock_guard<std::mutex> lock(mGainMutex);
    // Two enrolled fingers can sit 11 steps apart, more than one correction can bridge.
    const int32_t step = v0cDistance(corrected, gain);
    if (mOtherGoodGain && std::abs(step) == kMaxV0cCorrection &&
        v0cDistance(*mOtherGoodGain, corrected) * step > 0) {
        return *mOtherGoodGain;
    }
    return corrected;
}

void SileadSensor::setLastGoodGain(const SileadGain& gain) {
    std::lock_guard<std::mutex> lock(mGainMutex);
    if (std::abs(v0cDistance(gain, mLastGoodGain)) > kMaxV0cCorrection) {
        mOtherGoodGain = mLastGoodGain;
    }
    mLastGoodGain = gain;
}

void SileadSensor::resetLastGoodGain() {
    std::lock_guard<std::mutex> lock(mGainMutex);
    mLastGoodGain = SileadGain{};
    mOtherGoodGain.reset();
}

SileadGain SileadSensor::lastGoodGain() const {
    std::lock_guard<std::mutex> lock(mGainMutex);
    return mLastGoodGain;
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
