#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

enum class AlgoFrameStatus {
    Ok,
    Mismatch,
    QualityFailed,
    CoverageFailed,
    QualityCoverageFailed,
    SameArea,
    DuplicateFinger,
    NoSpace,
    Error,
};

struct AlgoImageBuffer {
    uint8_t* data = nullptr;
    void (*freeFn)(void*) = nullptr;

    ~AlgoImageBuffer() { reset(); }
    AlgoImageBuffer() = default;
    AlgoImageBuffer(const AlgoImageBuffer&) = delete;
    AlgoImageBuffer& operator=(const AlgoImageBuffer&) = delete;
    AlgoImageBuffer(AlgoImageBuffer&& other) noexcept
        : data(other.data), freeFn(other.freeFn) {
        other.data = nullptr;
        other.freeFn = nullptr;
    }
    AlgoImageBuffer& operator=(AlgoImageBuffer&& other) noexcept {
        if (this != &other) {
            reset();
            data = other.data;
            freeFn = other.freeFn;
            other.data = nullptr;
            other.freeFn = nullptr;
        }
        return *this;
    }

    void reset() {
        if (data && freeFn) {
            freeFn(data);
        }
        data = nullptr;
        freeFn = nullptr;
    }
};

/**
 * Wrapper around Silead's proprietary libsl_fp_nosec.so matching/enrollment engine.
 * All calls into libsl_fp_nosec.so are serialized via mMutex.
 */
class SileadAlgo {
  public:
    static constexpr uint32_t kTplStoreThreshold = 4;

    SileadAlgo() = default;
    ~SileadAlgo();

    SileadAlgo(const SileadAlgo&) = delete;
    SileadAlgo& operator=(const SileadAlgo&) = delete;

    bool init();
    void deinit();
    bool isReady() const { return mInitialized; }

    AlgoImageBuffer allocImageBuffer();

    bool loadTemplate(int32_t fid, const std::vector<uint8_t>& data);
    bool removeTemplate(int32_t fid);
    void clearTemplates();
    bool reinit();

    int32_t templateCount();
    std::vector<int32_t> enrolledFids();

    AlgoFrameStatus authenticateFrame(const uint8_t* frame5760, int32_t* outMatchedFid);

    /**
     * Checks quality and adds the frame to the active enrollment session.
     * On success, outRemaining receives the remaining step count (0 when complete).
     */
    AlgoFrameStatus enrollAddFrame(const uint8_t* frame5760, int32_t* outRemaining);

    /**
     * Finalizes enrollment: extracts the serialized template bytes for `fid` and
     * registers it in the active auth table when `commit` is true.
     */
    bool enrollFinish(int32_t fid, bool commit, std::vector<uint8_t>* outTemplate);

    /**
     * Runs template learning in RAM; only emits `outUpdatedTpl` every kTplStoreThreshold
     * matches to avoid flash thrash.
     */
    bool maybeUpdateTemplate(int32_t fid, uint32_t storeThreshold,
                             std::vector<uint8_t>* outUpdatedTpl);

    /**
     * Evaluates a 32x32 partial (isFull=false) or 36x160 full (isFull=true) frame via
     * silfp_algo_check_image (FineTune/MatchData) and returns updated (v0c, v20),
     * whether another AGC step is needed, and whether finger lift was detected.
     */
    bool checkAgcFrame(const uint8_t* frameBuf, bool isFull, uint32_t* ioV0c, uint32_t* ioV20,
                       bool* outNeedMore, bool* outNoFinger);

  private:
    struct Sym;

    bool initAlgoLocked();
    void releaseAlgoLocked();

    void* mLibHandle = nullptr;
    Sym* mSym = nullptr;
    const void* mCfg6157b = nullptr;
    bool mInitialized = false;
    bool mEnrollActive = false;
    std::mutex mMutex;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
