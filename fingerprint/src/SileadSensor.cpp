#define LOG_TAG "SileadSensor"

#include "SileadSensor.h"

#include <android-base/logging.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <ios>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

// Exact GSL6157B register tables verified from libsl_fp_nosec.so.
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

constexpr sil_reg_pair kRegUpInt[] = {
        {0x000000bf, 0x00000000}, {0xff08084c, 0x00000000}, {0xff080034, 0x12001000},
        {0xff080038, 0x0f000020}, {0xff080124, 0x00000018}, {0xff080128, 0x80000000},
        {0xff08012c, 0x80000000}, {0xff080160, 0xa0010801}, {0xff010004, 0x00000900},
        {0xff000080, 0x00000701}, {0x00000090, 0x0000800b}, {0xff000020, 0x00229999},
        {0xff08000c, 0x00007979}, {0xff080030, 0x011c0001},
};

struct FrameStats {
    int32_t mean = 0;
    int32_t contrast = 0;
    uint8_t minVal = 255;
    uint8_t maxVal = 0;
};

FrameStats computePartialStats(const uint8_t* buf, uint32_t len) {
    uint64_t sum = 0;
    uint8_t minV = 255;
    uint8_t maxV = 0;
    for (uint32_t i = 0; i < len; ++i) {
        const uint8_t px = buf[i];
        sum += px;
        if (px < minV) minV = px;
        if (px > maxV) maxV = px;
    }
    const int32_t mean = static_cast<int32_t>(sum / len);
    uint64_t devSum = 0;
    for (uint32_t i = 0; i < len; ++i) {
        devSum += static_cast<uint64_t>(std::abs(static_cast<int32_t>(buf[i]) - mean));
    }
    return FrameStats{mean, static_cast<int32_t>(devSum / len), minV, maxV};
}

uint32_t adjustV0cProportional(uint32_t v0c, int32_t mean) {
    // GSL6157B 0xff08000c carries hi=0x66 (fixed) and lo=DC offset.
    // Higher DC lowers image brightness (mean); lower DC raises brightness.
    constexpr int32_t kTargetMean = 128;
    const int32_t err = mean - kTargetMean;
    int32_t delta = err / 10;
    if (delta == 0 && std::abs(err) > 16) {
        delta = (err > 0) ? 1 : -1;
    }
    delta = std::clamp(delta, -12, 12);

    const int32_t hi = static_cast<int32_t>((v0c >> 8) & 0xff);
    const int32_t lo = std::clamp(static_cast<int32_t>(v0c & 0xff) + delta, 0x10, 0xe8);
    return static_cast<uint32_t>((hi << 8) | lo);
}

int64_t steadyNowMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(
                   std::chrono::steady_clock::now().time_since_epoch())
            .count();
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
    return mDevice->execRegs(kRegNormal, sizeof(kRegNormal) / sizeof(kRegNormal[0]),
                             SIL_EXEC_F_INVAL_PAGE);
}

bool SileadSensor::enterNormalMode() {
    if (!mDevice || !mDevice->isOpen()) {
        return false;
    }
    return mDevice->execRegs(kRegNormal, sizeof(kRegNormal) / sizeof(kRegNormal[0]), 0);
}

IrqWaitResult SileadSensor::waitForFingerDown(uint32_t timeoutMs,
                                              const std::atomic<bool>& cancelFlag) {
    if (!mDevice || !mDevice->isOpen()) {
        return IrqWaitResult::Error;
    }
    if (cancelFlag.load()) {
        return IrqWaitResult::Canceled;
    }

    if (!mDevice->execRegs(kRegDownInt, sizeof(kRegDownInt) / sizeof(kRegDownInt[0]), 0)) {
        return IrqWaitResult::Error;
    }
    if (!mDevice->enableIrq()) {
        return IrqWaitResult::Error;
    }

    bool high = false;
    if (mDevice->getIrqStatus(&high) && high) {
        mDevice->disableIrq();
        return cancelFlag.load() ? IrqWaitResult::Canceled : IrqWaitResult::Irq;
    }

    const int64_t deadlineMs = timeoutMs ? (steadyNowMs() + timeoutMs) : 0;
    IrqWaitResult res = IrqWaitResult::Timeout;

    for (;;) {
        if (cancelFlag.load()) {
            res = IrqWaitResult::Canceled;
            break;
        }
        uint32_t sliceMs = 0;
        if (deadlineMs > 0) {
            const int64_t rem = deadlineMs - steadyNowMs();
            if (rem <= 0) {
                res = IrqWaitResult::Timeout;
                break;
            }
            sliceMs = static_cast<uint32_t>(rem);
        }

        res = mDevice->waitIrq(sliceMs, 0);
        if (res != IrqWaitResult::Irq) {
            break;
        }

        // enable_irq can replay a stale edge latched while disabled; verify line is high.
        if (!mDevice->getIrqStatus(&high) || high) {
            break;
        }
    }

    mDevice->disableIrq();
    return res;
}

IrqWaitResult SileadSensor::waitForFingerUp(uint32_t timeoutMs,
                                            const std::atomic<bool>& cancelFlag) {
    if (!mDevice || !mDevice->isOpen()) {
        return IrqWaitResult::Error;
    }
    if (cancelFlag.load()) {
        return IrqWaitResult::Canceled;
    }

    if (!mDevice->execRegs(kRegUpInt, sizeof(kRegUpInt) / sizeof(kRegUpInt[0]), 0)) {
        return IrqWaitResult::Error;
    }
    if (!mDevice->enableIrq()) {
        return IrqWaitResult::Error;
    }

    IrqWaitResult res = IrqWaitResult::Timeout;
    if (!cancelFlag.load()) {
        res = mDevice->waitIrq(timeoutMs, 0);
    } else {
        res = IrqWaitResult::Canceled;
    }
    mDevice->disableIrq();
    return res;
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

CaptureStatus SileadSensor::captureWithFastAgc(uint8_t* fullOut5760, SileadGain* outUsedGain,
                                               const std::atomic<bool>& cancelFlag,
                                               const AgcCheckFn& algoAgc) {
    if (!mDevice || !mDevice->isOpen() || !fullOut5760) {
        return CaptureStatus::SpiError;
    }
    if (cancelFlag.load()) {
        return CaptureStatus::Canceled;
    }

    if (!enterNormalMode()) {
        return CaptureStatus::SpiError;
    }

    SileadGain gain = lastGoodGain();
    uint8_t partialBuf[kPartialLen];
    // Matches cfg_gsl6157b: max_small=9 (byte[424]), max_full=5 (byte[423]).
    constexpr uint32_t kMaxPartialAgcSteps = 9;
    constexpr uint32_t kMaxFullAgcSteps = 5;
    constexpr uint32_t kMaxPartialNoFingerSteps = 3;

    // Phase 1: 32x32 partial AGC (converges DC/gain quickly over SPI).
    for (uint32_t step = 0; step < kMaxPartialAgcSteps; ++step) {
        if (cancelFlag.load()) {
            return CaptureStatus::Canceled;
        }
        uint32_t status = SIL_CAP_STATUS_SPI_ERR;
        if (!mDevice->captureFrame(SIL_CAP_MODE_PARTIAL, gain.v0c, gain.v20, SIL_CAP_F_SET_GAIN,
                                   partialBuf, sizeof(partialBuf), &status, 1500, 500)) {
            if (status == SIL_CAP_STATUS_TIMEOUT) {
                return CaptureStatus::Timeout;
            }
            return CaptureStatus::SpiError;
        }

        const FrameStats stats = computePartialStats(partialBuf, kPartialLen);
        const int32_t span = static_cast<int32_t>(stats.maxVal) - static_cast<int32_t>(stats.minVal);

        bool needMore = true;
        bool noFinger = false;
        const uint32_t prevV0c = gain.v0c;
        const uint32_t prevV20 = gain.v20;
        if (algoAgc && algoAgc(partialBuf, /*isFull=*/false, &gain.v0c, &gain.v20, &needMore,
                               &noFinger)) {
            // the down irq fires on approach, before the ridges touch the plate
            if (noFinger) {
                if (step + 1 >= kMaxPartialNoFingerSteps) {
                    return CaptureStatus::NoFinger;
                }
                continue;
            }
            if (!needMore) {
                break;
            }
            if (gain.v0c == prevV0c && gain.v20 == prevV20) {
                gain.v0c = adjustV0cProportional(gain.v0c, stats.mean);
            }
        } else {
            if (stats.mean >= 92 && stats.mean <= 164 && stats.contrast >= 3 && span >= 12) {
                break;
            }
            if (step >= 1 && span < 6 && (stats.mean < 8 || stats.mean > 247)) {
                return CaptureStatus::NoFinger;
            }
            gain.v0c = adjustV0cProportional(gain.v0c, stats.mean);
        }
    }

    // Phase 2: 36x160 full-frame AGC (reg_full uses 0x20227040 vs partial 0x20226040).
    for (uint32_t step = 0; step < kMaxFullAgcSteps; ++step) {
        if (cancelFlag.load()) {
            return CaptureStatus::Canceled;
        }

        uint32_t fullStatus = SIL_CAP_STATUS_SPI_ERR;
        if (!mDevice->captureFrame(SIL_CAP_MODE_FULL, gain.v0c, gain.v20, SIL_CAP_F_SET_GAIN,
                                   fullOut5760, kFullLen, &fullStatus, 1500, 500)) {
            if (fullStatus == SIL_CAP_STATUS_TIMEOUT) {
                return CaptureStatus::Timeout;
            }
            return CaptureStatus::SpiError;
        }

        if (!algoAgc) {
            break;
        }

        bool needMore = false;
        bool noFinger = false;
        const uint32_t prevV0c = gain.v0c;
        const uint32_t prevV20 = gain.v20;
        if (!algoAgc(fullOut5760, /*isFull=*/true, &gain.v0c, &gain.v20, &needMore, &noFinger)) {
            break;
        }
        if (noFinger) {
            return CaptureStatus::NoFinger;
        }
        if (!needMore) {
            break;
        }
        if (gain.v0c == prevV0c && gain.v20 == prevV20) {
            const FrameStats fstats = computePartialStats(fullOut5760, kFullLen);
            gain.v0c = adjustV0cProportional(gain.v0c, fstats.mean);
        }
    }

    const FrameStats fullStats = computePartialStats(fullOut5760, kFullLen);
    if (fullStats.contrast < 3 || (fullStats.maxVal - fullStats.minVal) < 12) {
        LOG(INFO) << "full frame low contrast: v0c=0x" << std::hex << gain.v0c
                  << " v20=0x" << gain.v20 << std::dec << " mean=" << fullStats.mean
                  << " min=" << static_cast<int>(fullStats.minVal)
                  << " max=" << static_cast<int>(fullStats.maxVal)
                  << " dev=" << fullStats.contrast;
    }

    if (outUsedGain) {
        *outUsedGain = gain;
    }
    return CaptureStatus::Ok;
}

void SileadSensor::setLastGoodGain(const SileadGain& gain) {
    mLastGoodV0c.store(gain.v0c);
    mLastGoodV20.store(gain.v20);
}

void SileadSensor::resetLastGoodGain() {
    mLastGoodV0c.store(0x0000666c);
    mLastGoodV20.store(0x00222244);
}

SileadGain SileadSensor::lastGoodGain() const {
    return SileadGain{mLastGoodV0c.load(), mLastGoodV20.load()};
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
