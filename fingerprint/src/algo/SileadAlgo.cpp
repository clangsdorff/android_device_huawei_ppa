/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SileadAlgo"

#include "algo/SileadAlgo.h"

#include <android-base/logging.h>
#include <array>
#include <cstddef>
#include <cstring>
#include <dlfcn.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

constexpr uint32_t kImageW = SileadSensor::kFullWidth;
constexpr uint32_t kImageH = SileadSensor::kFullHeight;
constexpr uint32_t kPartialW = SileadSensor::kPartialWidth;
constexpr uint32_t kPartialH = SileadSensor::kPartialHeight;
constexpr uint32_t kDpi = 508;
constexpr uint32_t kMaxFids = 5;

// Error codes from Silead silead_error.h (returned negated by libsl_fp_nosec.so)
constexpr int32_t kErrEnrollDuplicate = -1017;
constexpr int32_t kErrSameArea = -1020;
constexpr int32_t kErrQualityFailed = -1021;
constexpr int32_t kErrCoverageFailed = -1022;
constexpr int32_t kErrQualityCoverageFailed = -1023;
constexpr int32_t kErrTemplateFull = -1033;

constexpr size_t kCfgIdentifyFarOff = 0x1bc;
constexpr size_t kCfgUpdateFarOff = 0x1c0;
constexpr size_t kCfgEnrollQualityThOff = 0x1c4;
constexpr size_t kCfgEnrollCoverageThOff = 0x1c6;
constexpr size_t kCfgQualityThOff = 0x1c8;
constexpr size_t kCfgCoverageThOff = 0x1c9;
constexpr size_t kCfgAreaThOff = 0x1cc;
// cfg_gsl6157b in libsl_fp_nosec.so ships non-PB threshold values (23070/24596);
// once enroll or adaptive celue reloads them into g_far_high, pb_match_result_get_decision_at
// compares enum 0..25 against 23070 and rejects every match. Use PB_FAR enum values matching
// libsl_fp_algo.so defaults and the other GSL chip tables (17 = 1:50k, 21 = 1:1M).
constexpr uint32_t kBadIdentifyFar = 23070u;
constexpr uint32_t kBadUpdateFar = 24596u;
constexpr uint32_t kPbIdentifyFar = 17u;
constexpr uint32_t kPbUpdateFar = 21u;
constexpr uint16_t kDefaultAreaTh = 2525u;
// Bare-plate phantom touches report coverage 0; real partial touches stay well above this.
constexpr int32_t kNoFingerCoverage = 10;

template <typename T>
T readLe(const uint8_t* buf, size_t off) {
    T val{};
    std::memcpy(&val, buf + off, sizeof(T));
    return val;
}

template <typename T>
void writeLe(uint8_t* buf, size_t off, T val) {
    std::memcpy(buf + off, &val, sizeof(T));
}

// ABI layout of silfp_algo_check_image state verified in libsl_fp_nosec.so (0x21d90 / 0x2f930)
struct SilAlgoGainState {
    uint32_t v0c;
    uint32_t v20;
    uint32_t v2c;
    uint32_t v24;
    uint32_t updated;
    uint32_t changed;
    uint32_t isFull;
    uint32_t pad1c;
    const uint8_t* imgBuf;
    uint32_t w;
    uint32_t h;
    uint32_t fdt;
    int32_t imgstate;
};

static_assert(sizeof(SilAlgoGainState) == 0x38, "SilAlgoGainState size mismatch");
static_assert(offsetof(SilAlgoGainState, fdt) == 0x30, "SilAlgoGainState fdt offset mismatch");
static_assert(offsetof(SilAlgoGainState, imgstate) == 0x34,
              "SilAlgoGainState imgstate offset mismatch");

template <typename Fn>
bool loadSym(void* handle, const char* name, Fn* out) {
    *out = reinterpret_cast<Fn>(dlsym(handle, name));
    if (!*out) {
        LOG(ERROR) << "dlsym failed for " << name << ": " << dlerror();
        return false;
    }
    return true;
}

AlgoFrameStatus mapQualityError(int32_t err) {
    if (err == kErrCoverageFailed) {
        return AlgoFrameStatus::CoverageFailed;
    }
    if (err == kErrQualityCoverageFailed) {
        return AlgoFrameStatus::QualityCoverageFailed;
    }
    return AlgoFrameStatus::QualityFailed;
}

}  // namespace

struct SileadAlgo::Sym {
    int32_t (*algoInit)(const void* cfg) = nullptr;
    void (*algoRelease)() = nullptr;
    uint8_t* (*getImageBuf)() = nullptr;
    uint32_t (*getImageBufSize)() = nullptr;
    void (*freeImageBuf)(void* buf) = nullptr;
    int32_t (*getImageQuality)(const uint8_t* img, uint8_t* outImg, uint32_t h, uint32_t w,
                               uint32_t wdpi, uint32_t hdpi, uint32_t* outQ,
                               uint32_t* outArea) = nullptr;
    int32_t (*checkImage)(SilAlgoGainState* state, const uint8_t* partialBuf) = nullptr;
    int32_t (*auth)(const uint8_t* img, uint32_t* outFid, int32_t* outCoverage,
                    int32_t* outQuality) = nullptr;
    int32_t (*authAddTpl)(uint32_t fid, const uint8_t* tpl, uint32_t len) = nullptr;
    int32_t (*authDelTpl)(uint32_t fid) = nullptr;
    int32_t (*authUpdateTpl)(uint32_t fid, uint32_t storeThreshold) = nullptr;
    uint8_t* (*getUpdateTpl)(uint32_t fid, uint32_t* outLen) = nullptr;
    int32_t (*getTplNum)() = nullptr;
    int32_t (*getTplFids)(uint32_t* fids, uint32_t maxCount) = nullptr;
    int32_t (*enrollAdd)(const void* cfg, const uint8_t* img, uint32_t* outRemaining) = nullptr;
    uint8_t* (*enrollGetTpl)(uint32_t* outLen) = nullptr;
    int32_t (*enrollEnd)(int32_t status, uint32_t fid) = nullptr;
    int32_t (*enrollRelease)() = nullptr;
    uint32_t (*getMaxTplSize)() = nullptr;
    void (*fineTuneReset)() = nullptr;
};

void SileadAlgo::DlHandleDeleter::operator()(void* handle) const {
    if (handle) {
        dlclose(handle);
    }
}

SileadAlgo::SileadAlgo() = default;

SileadAlgo::~SileadAlgo() {
    deinit();
}

bool SileadAlgo::init() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mReady.load(std::memory_order_acquire)) {
        return true;
    }

    void* rawHandle = dlopen("libsl_fp_nosec.so", RTLD_NOW);
    if (!rawHandle) {
        rawHandle = dlopen("/vendor/lib64/libsl_fp_nosec.so", RTLD_NOW);
    }
    if (!rawHandle) {
        LOG(ERROR) << "dlopen(libsl_fp_nosec.so) failed: " << dlerror();
        return false;
    }
    mLibHandle.reset(rawHandle);
    mSym = std::make_unique<Sym>();

    const void* rawCfg = dlsym(mLibHandle.get(), "cfg_gsl6157b");
    bool ok = (rawCfg != nullptr);
    if (!ok) {
        LOG(ERROR) << "dlsym failed for cfg_gsl6157b";
    } else {
        mCfgBuf.resize(kCfg6157bSize);
        std::memcpy(mCfgBuf.data(), rawCfg, kCfg6157bSize);
        if (readLe<uint32_t>(mCfgBuf.data(), kCfgIdentifyFarOff) == kBadIdentifyFar) {
            writeLe<uint32_t>(mCfgBuf.data(), kCfgIdentifyFarOff, kPbIdentifyFar);
        }
        if (readLe<uint32_t>(mCfgBuf.data(), kCfgUpdateFarOff) == kBadUpdateFar) {
            writeLe<uint32_t>(mCfgBuf.data(), kCfgUpdateFarOff, kPbUpdateFar);
        }
        const uint16_t qTh = mCfgBuf[kCfgQualityThOff];
        const uint16_t covTh = mCfgBuf[kCfgCoverageThOff];
        if (readLe<uint16_t>(mCfgBuf.data(), kCfgEnrollQualityThOff) > 100u) {
            writeLe<uint16_t>(mCfgBuf.data(), kCfgEnrollQualityThOff, qTh);
        }
        if (readLe<uint16_t>(mCfgBuf.data(), kCfgEnrollCoverageThOff) > 100u) {
            writeLe<uint16_t>(mCfgBuf.data(), kCfgEnrollCoverageThOff, covTh);
        }
        if (readLe<uint16_t>(mCfgBuf.data(), kCfgAreaThOff) > 5000u) {
            writeLe<uint16_t>(mCfgBuf.data(), kCfgAreaThOff, kDefaultAreaTh);
        }
        mCfg6157b = mCfgBuf.data();
    }

    void* h = mLibHandle.get();
    ok = ok && loadSym(h, "silfp_algo_init", &mSym->algoInit);
    ok = ok && loadSym(h, "silfp_algo_release", &mSym->algoRelease);
    ok = ok && loadSym(h, "silfp_algo_get_image_buf", &mSym->getImageBuf);
    ok = ok && loadSym(h, "silfp_algo_get_image_buf_size", &mSym->getImageBufSize);
    ok = ok && loadSym(h, "silfp_algo_free_image_buf", &mSym->freeImageBuf);
    ok = ok && loadSym(h, "silfp_algo_get_image_quality", &mSym->getImageQuality);
    ok = ok && loadSym(h, "silfp_algo_check_image", &mSym->checkImage);
    ok = ok && loadSym(h, "silfp_algo_auth", &mSym->auth);
    ok = ok && loadSym(h, "silfp_algo_auth_add_tpl", &mSym->authAddTpl);
    ok = ok && loadSym(h, "silfp_algo_auth_del_tpl", &mSym->authDelTpl);
    ok = ok && loadSym(h, "silfp_algo_auth_update_tpl", &mSym->authUpdateTpl);
    ok = ok && loadSym(h, "silfp_algo_get_update_tpl", &mSym->getUpdateTpl);
    ok = ok && loadSym(h, "silfp_algo_get_tpl_num", &mSym->getTplNum);
    ok = ok && loadSym(h, "silfp_algo_get_tpl_fids", &mSym->getTplFids);
    ok = ok && loadSym(h, "silfp_algo_enroll_add", &mSym->enrollAdd);
    ok = ok && loadSym(h, "silfp_algo_enroll_get_tpl", &mSym->enrollGetTpl);
    ok = ok && loadSym(h, "silfp_algo_enroll_end", &mSym->enrollEnd);
    ok = ok && loadSym(h, "silfp_algo_enroll_release", &mSym->enrollRelease);
    ok = ok && loadSym(h, "silfp_algo_get_max_tpl_size", &mSym->getMaxTplSize);
    mSym->fineTuneReset = reinterpret_cast<void (*)()>(dlsym(h, "FineTune_Param_Reset"));

    if (!ok || !initAlgoLocked()) {
        releaseAlgoLocked();
        mSym.reset();
        mCfg6157b = nullptr;
        mCfgBuf.clear();
        mLibHandle.reset();
        mReady.store(false, std::memory_order_release);
        return false;
    }

    mReady.store(true, std::memory_order_release);
    LOG(INFO) << "libsl_fp_nosec.so initialized (imgSize=" << mSym->getImageBufSize()
              << " maxTpl=" << mSym->getMaxTplSize() << ")";
    return true;
}

void SileadAlgo::deinit() {
    std::lock_guard<std::mutex> lock(mMutex);
    mReady.store(false, std::memory_order_release);
    releaseAlgoLocked();
    mSym.reset();
    mCfg6157b = nullptr;
    mCfgBuf.clear();
    mLibHandle.reset();
}

bool SileadAlgo::initAlgoLocked() {
    if (!mSym || !mCfg6157b) {
        return false;
    }
    const int32_t r = mSym->algoInit(mCfg6157b);
    if (r < 0) {
        LOG(ERROR) << "silfp_algo_init failed: " << r;
        return false;
    }
    mAlgoActive = true;
    mEnrollActive = false;
    return true;
}

void SileadAlgo::clearAlgDeInitGlobalPtrLocked() {
    // libsl_fp_algo.so algDeInit (VA 0x1d7f8) frees *(load_bias + 0x137408) without clearing it,
    // causing a use-after-free in pb_static_pattern_detect_update / pb_spd_decode on reinit.
    // PT_LOAD[0] has p_vaddr=0x2000, so Bionic dladdr() reports dli_fbase = load_bias + 0x2000.
    constexpr uintptr_t kAlgDeInitVa = 0x1d7f8u;
    constexpr uintptr_t kDanglingPtrVa = 0x137408u;
    constexpr uintptr_t kMinLoadVaddr = 0x2000u;

    void* sym = dlsym(mLibHandle.get(), "algDeInit");
    if (!sym) {
        return;
    }
    Dl_info info{};
    if (dladdr(sym, &info) == 0 || info.dli_fbase == nullptr) {
        return;
    }
    const auto symAddr = reinterpret_cast<uintptr_t>(sym);
    const auto fbase = reinterpret_cast<uintptr_t>(info.dli_fbase);
    const uintptr_t rel = symAddr - fbase;
    if (rel == kAlgDeInitVa || rel == (kAlgDeInitVa - kMinLoadVaddr)) {
        const uintptr_t loadBias = symAddr - kAlgDeInitVa;
        *reinterpret_cast<void**>(loadBias + kDanglingPtrVa) = nullptr;
    }
}

void SileadAlgo::releaseAlgoLocked() {
    if (!mAlgoActive || !mSym) {
        return;
    }
    if (mEnrollActive) {
        mSym->enrollRelease();
        mEnrollActive = false;
    }
    mSym->algoRelease();
    mAlgoActive = false;
    clearAlgDeInitGlobalPtrLocked();
}

AlgoImageBuffer SileadAlgo::allocImageBuffer() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym) {
        return {};
    }
    return AlgoImageBuffer(mSym->getImageBuf(), mSym->freeImageBuf);
}

bool SileadAlgo::loadTemplate(int32_t fid, const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym || fid <= 0 || data.empty()) {
        return false;
    }
    const int32_t r = mSym->authAddTpl(static_cast<uint32_t>(fid), data.data(),
                                       static_cast<uint32_t>(data.size()));
    if (r < 0) {
        LOG(WARNING) << "silfp_algo_auth_add_tpl(fid=" << fid << ") failed: " << r;
        return false;
    }
    return true;
}

bool SileadAlgo::removeTemplate(int32_t fid) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym || fid <= 0) {
        return false;
    }
    return mSym->authDelTpl(static_cast<uint32_t>(fid)) >= 0;
}

void SileadAlgo::clearTemplates() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym) {
        return;
    }
    if (mEnrollActive) {
        mSym->enrollRelease();
        mEnrollActive = false;
    }
    uint32_t fids[kMaxFids] = {};
    const int32_t n = mSym->getTplFids(fids, kMaxFids);
    for (int32_t i = 0; i < n && i < static_cast<int32_t>(kMaxFids); ++i) {
        if (fids[i] != 0) {
            mSym->authDelTpl(fids[i]);
        }
    }
}

bool SileadAlgo::reinit() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mSym || !mCfg6157b) {
        return false;
    }
    releaseAlgoLocked();
    if (!initAlgoLocked()) {
        mReady.store(false, std::memory_order_release);
        return false;
    }
    mReady.store(true, std::memory_order_release);
    return true;
}

int32_t SileadAlgo::templateCount() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym) {
        return 0;
    }
    const int32_t n = mSym->getTplNum();
    return n > 0 ? n : 0;
}

std::vector<int32_t> SileadAlgo::enrolledFids() {
    std::lock_guard<std::mutex> lock(mMutex);
    std::vector<int32_t> out;
    if (!mAlgoActive || !mSym) {
        return out;
    }
    uint32_t fids[kMaxFids] = {};
    const int32_t n = mSym->getTplFids(fids, kMaxFids);
    for (int32_t i = 0; i < n && i < static_cast<int32_t>(kMaxFids); ++i) {
        if (fids[i] != 0) {
            out.push_back(static_cast<int32_t>(fids[i]));
        }
    }
    return out;
}

AlgoFrameStatus SileadAlgo::probeFingerCoverage(const uint8_t* frame5760, int32_t* outCoverage,
                                                int32_t* outQuality) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (outCoverage) {
        *outCoverage = -1;
    }
    if (outQuality) {
        *outQuality = -1;
    }
    if (!mAlgoActive || !mSym || !frame5760) {
        return AlgoFrameStatus::Error;
    }

    std::array<uint8_t, SileadSensor::kFullLen> qaBuf{};
    uint32_t iq = 0;
    uint32_t area = 0;
    const int32_t qr =
            mSym->getImageQuality(frame5760, qaBuf.data(), kImageH, kImageW, kDpi, kDpi, &iq, &area);
    const int32_t coverage = static_cast<int32_t>(area);
    const int32_t quality = static_cast<int32_t>(iq);
    if (outCoverage) {
        *outCoverage = coverage;
    }
    if (outQuality) {
        *outQuality = quality;
    }
    if (coverage < kNoFingerCoverage) {
        return AlgoFrameStatus::NoFinger;
    }
    if (qr < 0) {
        return mapQualityError(qr);
    }
    return AlgoFrameStatus::Ok;
}

AuthResult SileadAlgo::authenticateFrame(const uint8_t* frame5760) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym || !frame5760) {
        return {AlgoFrameStatus::Error, 0};
    }

    // SileadIdentifyImage only echoes cached quality/coverage globals written by
    // silfp_algo_get_image_quality; compute fresh metrics first to reject bare-plate
    // and unusable frames before spending ~50 ms in the matcher.
    std::array<uint8_t, SileadSensor::kFullLen> qaBuf{};
    uint32_t iq = 0;
    uint32_t area = 0;
    const int32_t qr =
            mSym->getImageQuality(frame5760, qaBuf.data(), kImageH, kImageW, kDpi, kDpi, &iq, &area);

    AuthResult res;
    res.coverage = static_cast<int32_t>(area);
    res.quality = static_cast<int32_t>(iq);

    if (res.coverage < kNoFingerCoverage) {
        res.rc = qr;
        res.status = AlgoFrameStatus::NoFinger;
        return res;
    }
    if (qr == kErrQualityCoverageFailed) {
        res.rc = qr;
        res.status = AlgoFrameStatus::QualityCoverageFailed;
        return res;
    }
    if (qr < 0 && qr != kErrCoverageFailed && qr != kErrQualityFailed) {
        res.rc = qr;
        res.status = AlgoFrameStatus::QualityFailed;
        return res;
    }

    uint32_t fid = 0;
    int32_t authCoverage = res.coverage;
    int32_t authQuality = res.quality;
    const int32_t r = mSym->auth(frame5760, &fid, &authCoverage, &authQuality);

    res.rc = r;
    if (r >= 0 && fid != 0) {
        res.status = AlgoFrameStatus::Ok;
        res.matchedFid = static_cast<int32_t>(fid);
        return res;
    }

    const auto* cfg = static_cast<const uint8_t*>(mCfg6157b);
    const int32_t qualityTh = cfg[kCfgQualityThOff];
    const int32_t coverageTh = cfg[kCfgCoverageThOff];
    if (r == -2) {
        res.status = AlgoFrameStatus::QualityFailed;
    } else if (res.coverage < coverageTh) {
        res.status = res.quality >= qualityTh ? AlgoFrameStatus::CoverageFailed
                                              : AlgoFrameStatus::QualityCoverageFailed;
    } else if (res.quality < qualityTh) {
        res.status = AlgoFrameStatus::QualityFailed;
    } else {
        res.status = AlgoFrameStatus::Mismatch;
    }
    return res;
}

EnrollStepResult SileadAlgo::enrollAddFrame(const uint8_t* frame5760) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym || !mCfg6157b || !frame5760) {
        return {AlgoFrameStatus::Error, 0};
    }

    std::array<uint8_t, SileadSensor::kFullLen> qaBuf{};
    uint32_t q = 0;
    uint32_t area = 0;
    const int32_t qr =
            mSym->getImageQuality(frame5760, qaBuf.data(), kImageH, kImageW, kDpi, kDpi, &q, &area);
    if (qr < 0) {
        LOG(INFO) << "enroll quality reject: qr=" << qr << " q=" << q << " area=" << area;
        return {mapQualityError(qr), 0};
    }

    uint32_t rem = 0;
    const int32_t r = mSym->enrollAdd(mCfg6157b, frame5760, &rem);
    mEnrollActive = true;
    const int32_t remaining = static_cast<int32_t>(rem);

    if (r >= 0) {
        LOG(INFO) << "enroll frame accepted: q=" << q << " area=" << area << " rem=" << rem;
        return {AlgoFrameStatus::Ok, remaining};
    }
    LOG(INFO) << "enroll_add reject: r=" << r << " q=" << q << " area=" << area << " rem=" << rem;
    if (r == kErrSameArea) {
        return {AlgoFrameStatus::SameArea, remaining};
    }
    if (r == kErrEnrollDuplicate) {
        return {AlgoFrameStatus::DuplicateFinger, remaining};
    }
    if (r == kErrTemplateFull) {
        return {AlgoFrameStatus::NoSpace, remaining};
    }
    return {AlgoFrameStatus::QualityFailed, remaining};
}

bool SileadAlgo::enrollFinish(int32_t fid, bool commit, std::vector<uint8_t>* outTemplate) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym) {
        return false;
    }

    bool ok = false;
    if (commit && fid > 0 && outTemplate) {
        uint32_t tplLen = 0;
        const uint8_t* ptr = mSym->enrollGetTpl(&tplLen);
        const uint32_t maxLen = mSym->getMaxTplSize();
        ok = (ptr != nullptr && tplLen > 0 && (maxLen == 0 || tplLen <= maxLen));
        if (ok) {
            outTemplate->assign(ptr, ptr + tplLen);
        } else {
            LOG(ERROR) << "silfp_algo_enroll_get_tpl invalid len=" << tplLen;
        }
        if (mSym->enrollEnd(ok ? 0 : -1, static_cast<uint32_t>(fid)) < 0) {
            ok = false;
        }
    } else if (mEnrollActive) {
        mSym->enrollEnd(-1, 0xffffffffu);
    }

    mEnrollActive = false;
    return ok;
}

bool SileadAlgo::maybeUpdateTemplate(int32_t fid, uint32_t storeThreshold,
                                     std::vector<uint8_t>* outUpdatedTpl) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (outUpdatedTpl) {
        outUpdatedTpl->clear();
    }
    if (!mAlgoActive || !mSym || fid <= 0) {
        return false;
    }

    if (mSym->authUpdateTpl(static_cast<uint32_t>(fid), storeThreshold) < 0) {
        return false;
    }

    uint32_t tplLen = 0;
    const uint8_t* ptr = mSym->getUpdateTpl(static_cast<uint32_t>(fid), &tplLen);
    if (!ptr || tplLen == 0) {
        return false;
    }
    if (outUpdatedTpl) {
        outUpdatedTpl->assign(ptr, ptr + tplLen);
    }
    return true;
}

AgcOutcome SileadAlgo::checkAgcFrame(const uint8_t* frameBuf, bool isFull, SileadGain* gain) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mAlgoActive || !mSym || !frameBuf || !gain) {
        return {};
    }

    SilAlgoGainState st{};
    st.v0c = gain->v0c;
    st.v20 = gain->v20;
    st.isFull = isFull ? 1u : 0u;
    st.imgBuf = frameBuf;
    st.w = isFull ? kImageW : kPartialW;
    st.h = isFull ? kImageH : kPartialH;

    const int32_t r = mSym->checkImage(&st, nullptr);
    if (st.changed) {
        gain->v0c = st.v0c;
        gain->v20 = st.v20;
    }

    // Matches fp_impl_gain_improve_internal (0x2f9ec..0x2fae8)
    AgcOutcome out;
    out.valid = true;
    if (st.fdt != 0) {
        if (st.imgstate == 0 || st.imgstate == -2) {
            out.noFinger = true;
        } else {
            out.needMore = true;
        }
    } else {
        out.needMore = ((r | 1) != 1);
    }
    return out;
}

void SileadAlgo::resetAgcState() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mAlgoActive && mSym && mSym->fineTuneReset) {
        mSym->fineTuneReset();
    }
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
