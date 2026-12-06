/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "hw/SileadSensor.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

enum class AlgoFrameStatus {
    Ok,
    Mismatch,
    NoFinger,
    QualityFailed,
    CoverageFailed,
    QualityCoverageFailed,
    SameArea,
    DuplicateFinger,
    NoSpace,
    Error,
};

struct AuthResult {
    AlgoFrameStatus status = AlgoFrameStatus::Error;
    int32_t matchedFid = 0;
    int32_t rc = 0;
    int32_t coverage = -1;
    int32_t quality = -1;
};

struct EnrollStepResult {
    AlgoFrameStatus status = AlgoFrameStatus::Error;
    int32_t remaining = 0;
};

class AlgoImageBuffer {
  public:
    AlgoImageBuffer() = default;
    AlgoImageBuffer(uint8_t* data, void (*freeFn)(void*)) : mData(data), mFreeFn(freeFn) {}
    ~AlgoImageBuffer() { reset(); }

    AlgoImageBuffer(const AlgoImageBuffer&) = delete;
    AlgoImageBuffer& operator=(const AlgoImageBuffer&) = delete;

    AlgoImageBuffer(AlgoImageBuffer&& other) noexcept
        : mData(other.mData), mFreeFn(other.mFreeFn) {
        other.mData = nullptr;
        other.mFreeFn = nullptr;
    }

    AlgoImageBuffer& operator=(AlgoImageBuffer&& other) noexcept {
        if (this != &other) {
            reset();
            mData = other.mData;
            mFreeFn = other.mFreeFn;
            other.mData = nullptr;
            other.mFreeFn = nullptr;
        }
        return *this;
    }

    uint8_t* data() const { return mData; }
    explicit operator bool() const { return mData != nullptr; }

    void reset() {
        if (mData && mFreeFn) {
            mFreeFn(mData);
        }
        mData = nullptr;
        mFreeFn = nullptr;
    }

  private:
    uint8_t* mData = nullptr;
    void (*mFreeFn)(void*) = nullptr;
};

class SileadAlgo {
  public:
    static constexpr uint32_t kTplStoreThreshold = 1;
    static constexpr size_t kCfg6157bSize = 0x51a;

    SileadAlgo();
    ~SileadAlgo();

    SileadAlgo(const SileadAlgo&) = delete;
    SileadAlgo& operator=(const SileadAlgo&) = delete;

    bool init();
    void deinit();
    bool isReady() const { return mReady.load(std::memory_order_acquire); }

    AlgoImageBuffer allocImageBuffer();

    bool loadTemplate(int32_t fid, const std::vector<uint8_t>& data);
    bool removeTemplate(int32_t fid);
    void clearTemplates();
    bool reinit();

    int32_t templateCount();
    std::vector<int32_t> enrolledFids();

    AuthResult authenticateFrame(const uint8_t* frame5760);
    AlgoFrameStatus probeFingerCoverage(const uint8_t* frame5760, int32_t* outCoverage,
                                        int32_t* outQuality);
    EnrollStepResult enrollAddFrame(const uint8_t* frame5760);
    bool enrollFinish(int32_t fid, bool commit, std::vector<uint8_t>* outTemplate);

    bool maybeUpdateTemplate(int32_t fid, uint32_t storeThreshold,
                             std::vector<uint8_t>* outUpdatedTpl);

    AgcOutcome checkAgcFrame(const uint8_t* frameBuf, bool isFull, SileadGain* gain);
    void resetAgcState();

  private:
    struct Sym;
    struct DlHandleDeleter {
        void operator()(void* handle) const;
    };

    bool initAlgoLocked();
    void releaseAlgoLocked();
    void clearAlgDeInitGlobalPtrLocked();

    std::unique_ptr<void, DlHandleDeleter> mLibHandle;
    std::unique_ptr<Sym> mSym;
    const void* mCfg6157b = nullptr;
    std::vector<uint8_t> mCfgBuf;
    std::atomic<bool> mReady{false};
    bool mAlgoActive = false;
    bool mEnrollActive = false;
    std::mutex mMutex;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
