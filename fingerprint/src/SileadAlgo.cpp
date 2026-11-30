#define LOG_TAG "SileadAlgo"

#include "SileadAlgo.h"

#include <android-base/logging.h>
#include <cstring>
#include <dlfcn.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

constexpr uint32_t kImageW = 36;
constexpr uint32_t kImageH = 160;
constexpr uint32_t kDpi = 508;
constexpr uint32_t kMaxFids = 5;

// Matches libsl_fp_nosec.so error codes (src/impl/include/silead_error.h)
constexpr int32_t kErrEnrollDuplicate = -1017;
constexpr int32_t kErrSameArea = -1020;
constexpr int32_t kErrQualityFailed = -1021;
constexpr int32_t kErrCoverageFailed = -1022;
constexpr int32_t kErrQualityCoverageFailed = -1023;
constexpr int32_t kErrAuthMismatch = -1031;
constexpr int32_t kErrTemplateFull = -1033;

// Matches silfp_algo_check_image state layout verified in libsl_fp_nosec.so (0x21d90 / 0x2f930)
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
    uint32_t fdt;       // offset 0x30: finger detect / lift flag (0 when finger is present)
    int32_t imgstate;   // offset 0x34: image state (0 or -2 with fdt!=0 => no finger)
};

static_assert(sizeof(SilAlgoGainState) == 0x38, "SilAlgoGainState size mismatch");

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
    int32_t (*auth)(const uint8_t* img, uint32_t* outFid, int32_t* outQ, int32_t* outCov) = nullptr;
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
};

SileadAlgo::~SileadAlgo() {
    deinit();
}

template <typename Fn>
static bool loadSym(void* handle, const char* name, Fn* out) {
    *out = reinterpret_cast<Fn>(dlsym(handle, name));
    if (!*out) {
        LOG(ERROR) << "dlsym failed for " << name << ": " << dlerror();
        return false;
    }
    return true;
}

bool SileadAlgo::init() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (mInitialized) {
        return true;
    }

    mLibHandle = dlopen("libsl_fp_nosec.so", RTLD_NOW);
    if (!mLibHandle) {
        mLibHandle = dlopen("/vendor/lib64/libsl_fp_nosec.so", RTLD_NOW);
    }
    if (!mLibHandle) {
        LOG(ERROR) << "Failed to dlopen libsl_fp_nosec.so: " << dlerror();
        return false;
    }

    mSym = new Sym();
    mCfg6157b = dlsym(mLibHandle, "cfg_gsl6157b");
    bool ok = (mCfg6157b != nullptr);
    if (!ok) {
        LOG(ERROR) << "dlsym failed for cfg_gsl6157b";
    }

    ok = ok && loadSym(mLibHandle, "silfp_algo_init", &mSym->algoInit);
    ok = ok && loadSym(mLibHandle, "silfp_algo_release", &mSym->algoRelease);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_image_buf", &mSym->getImageBuf);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_image_buf_size", &mSym->getImageBufSize);
    ok = ok && loadSym(mLibHandle, "silfp_algo_free_image_buf", &mSym->freeImageBuf);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_image_quality", &mSym->getImageQuality);
    ok = ok && loadSym(mLibHandle, "silfp_algo_check_image", &mSym->checkImage);
    ok = ok && loadSym(mLibHandle, "silfp_algo_auth", &mSym->auth);
    ok = ok && loadSym(mLibHandle, "silfp_algo_auth_add_tpl", &mSym->authAddTpl);
    ok = ok && loadSym(mLibHandle, "silfp_algo_auth_del_tpl", &mSym->authDelTpl);
    ok = ok && loadSym(mLibHandle, "silfp_algo_auth_update_tpl", &mSym->authUpdateTpl);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_update_tpl", &mSym->getUpdateTpl);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_tpl_num", &mSym->getTplNum);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_tpl_fids", &mSym->getTplFids);
    ok = ok && loadSym(mLibHandle, "silfp_algo_enroll_add", &mSym->enrollAdd);
    ok = ok && loadSym(mLibHandle, "silfp_algo_enroll_get_tpl", &mSym->enrollGetTpl);
    ok = ok && loadSym(mLibHandle, "silfp_algo_enroll_end", &mSym->enrollEnd);
    ok = ok && loadSym(mLibHandle, "silfp_algo_enroll_release", &mSym->enrollRelease);
    ok = ok && loadSym(mLibHandle, "silfp_algo_get_max_tpl_size", &mSym->getMaxTplSize);

    if (!ok || !initAlgoLocked()) {
        releaseAlgoLocked();
        delete mSym;
        mSym = nullptr;
        dlclose(mLibHandle);
        mLibHandle = nullptr;
        mCfg6157b = nullptr;
        return false;
    }

    mInitialized = true;
    LOG(INFO) << "libsl_fp_nosec.so initialized (imgSize=" << mSym->getImageBufSize()
              << " maxTpl=" << mSym->getMaxTplSize() << ")";
    return true;
}

void SileadAlgo::deinit() {
    std::lock_guard<std::mutex> lock(mMutex);
    releaseAlgoLocked();
    delete mSym;
    mSym = nullptr;
    mCfg6157b = nullptr;
    if (mLibHandle) {
        dlclose(mLibHandle);
        mLibHandle = nullptr;
    }
    mInitialized = false;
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
    mEnrollActive = false;
    return true;
}

void SileadAlgo::releaseAlgoLocked() {
    if (mInitialized && mSym) {
        if (mEnrollActive) {
            mSym->enrollRelease();
            mEnrollActive = false;
        }
        mSym->algoRelease();
        // Work around libsl_fp_algo.so algDeInit() (VA 0x1d7f8) freeing the global
        // pointer at base + 0x137408 without clearing it to NULL, which otherwise
        // triggers a Scudo double-free abort on a subsequent silfp_algo_release().
        void* algDeInitSym = dlsym(mLibHandle, "algDeInit");
        if (algDeInitSym) {
            Dl_info info{};
            if (dladdr(algDeInitSym, &info) != 0 && info.dli_fbase != nullptr) {
                const auto base = reinterpret_cast<uintptr_t>(info.dli_fbase);
                const auto off = reinterpret_cast<uintptr_t>(algDeInitSym) - base;
                if (off == 0x1d7f8u) {
                    *reinterpret_cast<void**>(base + 0x137408u) = nullptr;
                }
            }
        }
    }
}

AlgoImageBuffer SileadAlgo::allocImageBuffer() {
    std::lock_guard<std::mutex> lock(mMutex);
    AlgoImageBuffer out;
    if (!mInitialized || !mSym) {
        return out;
    }
    out.data = mSym->getImageBuf();
    out.freeFn = mSym->freeImageBuf;
    return out;
}

bool SileadAlgo::loadTemplate(int32_t fid, const std::vector<uint8_t>& data) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym || fid <= 0 || data.empty()) {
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
    if (!mInitialized || !mSym || fid <= 0) {
        return false;
    }
    const int32_t r = mSym->authDelTpl(static_cast<uint32_t>(fid));
    return r >= 0;
}

void SileadAlgo::clearTemplates() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym) {
        return;
    }
    if (mEnrollActive) {
        mSym->enrollRelease();
        mEnrollActive = false;
    }
    // Delete loaded templates individually instead of calling silfp_algo_release():
    // libsl_fp_algo.so algDeInit() frees a global buffer without clearing its pointer,
    // causing a Scudo double-free abort on a second release.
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
    if (!mInitialized || !mSym) {
        return false;
    }
    releaseAlgoLocked();
    if (!initAlgoLocked()) {
        mInitialized = false;
        return false;
    }
    return true;
}

int32_t SileadAlgo::templateCount() {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym) {
        return 0;
    }
    const int32_t n = mSym->getTplNum();
    return n > 0 ? n : 0;
}

std::vector<int32_t> SileadAlgo::enrolledFids() {
    std::lock_guard<std::mutex> lock(mMutex);
    std::vector<int32_t> out;
    if (!mInitialized || !mSym) {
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

AlgoFrameStatus SileadAlgo::authenticateFrame(const uint8_t* frame5760, int32_t* outMatchedFid) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (outMatchedFid) {
        *outMatchedFid = 0;
    }
    if (!mInitialized || !mSym || !frame5760) {
        return AlgoFrameStatus::Error;
    }

    uint32_t fid = 0;
    int32_t q = 0;
    int32_t cov = 0;
    const int32_t r = mSym->auth(frame5760, &fid, &q, &cov);
    LOG(INFO) << "auth r=" << r << " fid=" << fid << " q=" << q << " cov=" << cov;
    if (r >= 0 && fid != 0) {
        if (outMatchedFid) {
            *outMatchedFid = static_cast<int32_t>(fid);
        }
        return AlgoFrameStatus::Ok;
    }
    if (r == kErrAuthMismatch || r >= 0) {
        return AlgoFrameStatus::Mismatch;
    }
    if (r == -2 || r == kErrQualityFailed) {
        return AlgoFrameStatus::QualityFailed;
    }
    if (r == kErrCoverageFailed) {
        return AlgoFrameStatus::CoverageFailed;
    }
    if (r == kErrQualityCoverageFailed) {
        return AlgoFrameStatus::QualityCoverageFailed;
    }
    return AlgoFrameStatus::Mismatch;
}

AlgoFrameStatus SileadAlgo::enrollAddFrame(const uint8_t* frame5760, int32_t* outRemaining) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym || !mCfg6157b || !frame5760 || !outRemaining) {
        return AlgoFrameStatus::Error;
    }

    uint32_t q = 0;
    uint32_t area = 0;
    const int32_t qr =
            mSym->getImageQuality(frame5760, nullptr, kImageH, kImageW, kDpi, kDpi, &q, &area);
    if (qr < 0) {
        LOG(INFO) << "enroll quality reject: qr=" << qr << " q=" << q << " area=" << area;
        if (qr == kErrQualityFailed) return AlgoFrameStatus::QualityFailed;
        if (qr == kErrCoverageFailed) return AlgoFrameStatus::CoverageFailed;
        if (qr == kErrQualityCoverageFailed) return AlgoFrameStatus::QualityCoverageFailed;
        return AlgoFrameStatus::QualityFailed;
    }

    uint32_t rem = 0;
    const int32_t r = mSym->enrollAdd(mCfg6157b, frame5760, &rem);
    mEnrollActive = true;
    *outRemaining = static_cast<int32_t>(rem);

    if (r >= 0) {
        LOG(INFO) << "enroll frame accepted: q=" << q << " area=" << area << " rem=" << rem;
        return AlgoFrameStatus::Ok;
    }
    LOG(INFO) << "enroll_add reject: r=" << r << " q=" << q << " area=" << area << " rem=" << rem;
    if (r == kErrSameArea) return AlgoFrameStatus::SameArea;
    if (r == kErrEnrollDuplicate) return AlgoFrameStatus::DuplicateFinger;
    if (r == kErrTemplateFull) return AlgoFrameStatus::NoSpace;
    return AlgoFrameStatus::QualityFailed;
}

bool SileadAlgo::enrollFinish(int32_t fid, bool commit, std::vector<uint8_t>* outTemplate) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym) {
        return false;
    }

    bool ok = true;
    if (commit && fid > 0 && outTemplate) {
        uint32_t tplLen = 0;
        const uint8_t* ptr = mSym->enrollGetTpl(&tplLen);
        const uint32_t maxLen = mSym->getMaxTplSize();
        if (!ptr || tplLen == 0 || (maxLen > 0 && tplLen > maxLen)) {
            LOG(ERROR) << "silfp_algo_enroll_get_tpl invalid len=" << tplLen;
            ok = false;
        } else {
            outTemplate->assign(ptr, ptr + tplLen);
        }
        const int32_t er = mSym->enrollEnd(ok ? 0 : -1, static_cast<uint32_t>(fid));
        if (er < 0) {
            ok = false;
        }
    } else {
        if (mEnrollActive) {
            mSym->enrollEnd(-1, 0xffffffffu);
        }
        ok = false;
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
    if (!mInitialized || !mSym || fid <= 0) {
        return false;
    }

    const int32_t ur = mSym->authUpdateTpl(static_cast<uint32_t>(fid), storeThreshold);
    if (ur < 0) {
        // Updated in RAM only; storeThreshold not yet reached.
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

bool SileadAlgo::checkAgcFrame(const uint8_t* frameBuf, bool isFull, uint32_t* ioV0c,
                               uint32_t* ioV20, bool* outNeedMore, bool* outNoFinger) {
    std::lock_guard<std::mutex> lock(mMutex);
    if (!mInitialized || !mSym || !frameBuf || !ioV0c || !ioV20) {
        return false;
    }

    SilAlgoGainState st{};
    st.v0c = *ioV0c;
    st.v20 = *ioV20;
    st.v2c = 0;
    st.v24 = 0;
    st.isFull = isFull ? 1 : 0;
    st.imgBuf = frameBuf;
    st.w = isFull ? kImageW : 32;
    st.h = isFull ? kImageH : 32;

    const int32_t r = mSym->checkImage(&st, nullptr);
    if (st.changed) {
        *ioV0c = st.v0c;
        *ioV20 = st.v20;
    }

    // Matches fp_impl_gain_improve_internal (0x2f9ec..0x2fae8):
    // fdt!=0 with imgstate==0 or -2 => finger lifted;
    // fdt==0 => (r | 1) == 1 (r==0 or 1) means AGC converged, r==2 means keep tuning.
    bool noFinger = false;
    bool needMore = false;
    if (st.fdt != 0) {
        if (st.imgstate == 0 || st.imgstate == -2) {
            noFinger = true;
        } else {
            needMore = true;
        }
    } else {
        needMore = ((r | 1) != 1);
    }

    if (outNoFinger) {
        *outNoFinger = noFinger;
    }
    if (outNeedMore) {
        *outNeedMore = needMore;
    }
    return true;
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
