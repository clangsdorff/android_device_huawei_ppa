#define LOG_TAG "FingerprintSession"

#include "Session.h"

#include <android-base/logging.h>
#include <algorithm>
#include <chrono>
#include <endian.h>
#include <random>
#include <time.h>

namespace aidl::android::hardware::biometrics::fingerprint {
namespace {

constexpr int32_t kMaxEnrollments = 5;
constexpr int32_t kTimedLockoutThreshold = 5;
constexpr int32_t kPermanentLockoutThreshold = 20;
constexpr int64_t kTimedLockoutDurationMs = 30000;
constexpr uint32_t kEnrollTimeoutMs = 120000;
constexpr uint32_t kFingerUpWaitMs = 3000;
constexpr int32_t kAuthMaxAttemptsPerPress = 2;
constexpr int32_t kAuthMaxCapturesPerPress = 4;

int64_t bootTimeMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL +
           static_cast<int64_t>(ts.tv_nsec / 1000000LL);
}

int64_t randomNonZero64() {
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    int64_t v = 0;
    while (v == 0) {
        v = static_cast<int64_t>(gen());
    }
    return v;
}

AcquiredInfo mapAlgoErrorToAcquired(ppa::AlgoFrameStatus st) {
    switch (st) {
        case ppa::AlgoFrameStatus::CoverageFailed:
        case ppa::AlgoFrameStatus::QualityCoverageFailed:
            return AcquiredInfo::PARTIAL;
        case ppa::AlgoFrameStatus::SameArea:
            return AcquiredInfo::IMMOBILE;
        case ppa::AlgoFrameStatus::QualityFailed:
        default:
            return AcquiredInfo::INSUFFICIENT;
    }
}

}  // namespace

ndk::ScopedAStatus Session::CancellationSignalImpl::cancel() {
    mToken->canceled.store(true);
    if (auto session = mSession.lock()) {
        session->cancelActiveOperation();
    }
    return ndk::ScopedAStatus::ok();
}

void Session::onClientDeath(void* cookie) {
    auto* dc = static_cast<DeathCookie*>(cookie);
    if (!dc) {
        return;
    }
    if (auto session = dc->session.lock()) {
        LOG(INFO) << "Client died, closing session";
        session->close();
    }
}

void Session::onDeathUnlinked(void* cookie) {
    delete static_cast<DeathCookie*>(cookie);
}

Session::Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb,
                 ppa::SileadSensor* sensor, ppa::SileadAlgo* algo)
    : mCb(std::move(cb)),
      mSensor(sensor),
      mAlgo(algo),
      mStorage(userId) {
    LOG(INFO) << "Session opened (sensorId=" << sensorId << ", userId=" << userId << ")";
    reloadUserDatabase();
    mWorkerThread = std::thread(&Session::workerLoop, this);
}

Session::~Session() {
    mShuttingDown.store(true);
    cancelActiveOperation();
    interruptTail();
    {
        std::lock_guard<std::mutex> lock(mQueueMutex);
        mQueueCv.notify_all();
    }
    if (mWorkerThread.joinable()) {
        mWorkerThread.join();
    }
    if (mDeathRecipient) {
        AIBinder_DeathRecipient_delete(mDeathRecipient);
        mDeathRecipient = nullptr;
    }
}

void Session::linkToDeath(AIBinder* binder) {
    if (!binder) {
        return;
    }
    if (!mDeathRecipient) {
        mDeathRecipient = AIBinder_DeathRecipient_new(onClientDeath);
        AIBinder_DeathRecipient_setOnUnlinked(mDeathRecipient, onDeathUnlinked);
    }
    auto* cookie = new DeathCookie{ref<Session>()};
    const binder_status_t st = AIBinder_linkToDeath(binder, mDeathRecipient, cookie);
    if (st != STATUS_OK) {
        LOG(WARNING) << "AIBinder_linkToDeath failed: " << st;
        delete cookie;
    }
}

void Session::workerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(mQueueMutex);
            mQueueCv.wait(lock, [this] { return mShuttingDown.load() || !mQueue.empty(); });
            if (mShuttingDown.load() && mQueue.empty()) {
                return;
            }
            task = std::move(mQueue.front());
            mQueue.pop_front();
        }
        if (task) {
            task();
        }
    }
}

void Session::enqueueTask(std::function<void()> task) {
    std::lock_guard<std::mutex> lock(mQueueMutex);
    if (!mShuttingDown.load()) {
        mQueue.push_back(std::move(task));
        mQueueCv.notify_one();
    }
}

void Session::cancelActiveOperation() {
    {
        std::lock_guard<std::mutex> lock(mQueueMutex);
        if (mActiveToken) {
            mActiveToken->canceled.store(true);
        }
    }
    mSensor->cancelPendingWait();
}

void Session::interruptTail() {
    mTailCancel.store(true);
    mSensor->cancelPendingWait();
    std::lock_guard<std::mutex> lock(mTailMutex);
    if (mTailThread.joinable()) {
        mTailThread.join();
    }
    mTailCancel.store(false);
}

void Session::launchPostUnlockTail(int32_t matchedFid, ppa::SileadGain matchedGain,
                                   bool persistMeta) {
    interruptTail();

    std::lock_guard<std::mutex> lock(mTailMutex);
    mTailCancel.store(false);
    mTailThread = std::thread([this, matchedFid, matchedGain, persistMeta]() {
        mSensor->setLastGoodGain(matchedGain);

        std::vector<uint8_t> updatedTpl;
        if (!mTailCancel.load() &&
            mAlgo->maybeUpdateTemplate(matchedFid, ppa::SileadAlgo::kTplStoreThreshold,
                                       &updatedTpl)) {
            if (!mStorage.saveTemplate(matchedFid, updatedTpl)) {
                LOG(WARNING) << "Async template update write failed for fid=" << matchedFid;
            }
        }

        if (persistMeta && !mTailCancel.load()) {
            ppa::UserMeta metaCopy;
            {
                std::lock_guard<std::mutex> stLock(mStateMutex);
                metaCopy = mMeta;
            }
            mStorage.saveMeta(metaCopy);
        }

        if (!mTailCancel.load()) {
            mSensor->waitForFingerUp(kFingerUpWaitMs, mTailCancel);
        }
    });
}

void Session::reloadUserDatabase(bool reinitAlgo) {
    mStorage.ensureDirs();
    const auto templates = mStorage.loadAllTemplates();

    if (reinitAlgo) {
        if (!mAlgo->reinit()) {
            LOG(ERROR) << "Failed to reinitialize SileadAlgo after enrollment";
            mAlgo->clearTemplates();
        }
    } else {
        mAlgo->clearTemplates();
    }
    std::vector<int32_t> loaded;
    for (const auto& [fid, bytes] : templates) {
        if (mAlgo->loadTemplate(fid, bytes)) {
            loaded.push_back(fid);
        }
    }

    std::lock_guard<std::mutex> lock(mStateMutex);
    mEnrolledFids = std::move(loaded);
    if (!mStorage.loadMeta(&mMeta)) {
        mMeta = ppa::UserMeta{};
        if (!mEnrolledFids.empty()) {
            mMeta.authenticatorId = static_cast<uint64_t>(randomNonZero64());
        }
        mStorage.saveMeta(mMeta);
    } else if (!mEnrolledFids.empty() && mMeta.authenticatorId == 0) {
        mMeta.authenticatorId = static_cast<uint64_t>(randomNonZero64());
        mStorage.saveMeta(mMeta);
    }
}

bool Session::checkLockoutBeforeAuth() {
    std::lock_guard<std::mutex> lock(mStateMutex);
    if (mMeta.permanentLockout) {
        mCb->onLockoutPermanent();
        return true;
    }
    if (mMeta.lockoutUntilBootMs > 0) {
        const int64_t now = bootTimeMs();
        if (now < mMeta.lockoutUntilBootMs &&
            (mMeta.lockoutUntilBootMs - now) <= kTimedLockoutDurationMs) {
            mCb->onLockoutTimed(mMeta.lockoutUntilBootMs - now);
            return true;
        }
        // Timed lockout expired or stale from an earlier boot; keep failedAttempts toward permanent.
        mMeta.lockoutUntilBootMs = 0;
        mStorage.saveMeta(mMeta);
        mCb->onLockoutCleared();
    }
    return false;
}

void Session::recordAuthFailure() {
    bool triggerPermanent = false;
    int64_t triggerTimedMs = 0;

    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        mMeta.failedAttempts += 1;
        if (mMeta.failedAttempts >= kPermanentLockoutThreshold) {
            mMeta.permanentLockout = true;
            mMeta.lockoutUntilBootMs = 0;
            triggerPermanent = true;
        } else if ((mMeta.failedAttempts % kTimedLockoutThreshold) == 0) {
            mMeta.lockoutUntilBootMs = bootTimeMs() + kTimedLockoutDurationMs;
            triggerTimedMs = kTimedLockoutDurationMs;
        }
        mStorage.saveMeta(mMeta);
    }

    if (triggerPermanent) {
        mCb->onLockoutPermanent();
    } else if (triggerTimedMs > 0) {
        mCb->onLockoutTimed(triggerTimedMs);
    }
}

void Session::clearLockoutInMemory(bool* outChanged) {
    std::lock_guard<std::mutex> lock(mStateMutex);
    const bool changed =
            (mMeta.failedAttempts != 0 || mMeta.lockoutUntilBootMs != 0 || mMeta.permanentLockout);
    mMeta.failedAttempts = 0;
    mMeta.lockoutUntilBootMs = 0;
    mMeta.permanentLockout = false;
    if (outChanged) {
        *outChanged = changed;
    }
}

keymaster::HardwareAuthToken Session::buildAuthToken(int64_t operationId) const {
    keymaster::HardwareAuthToken hat;
    hat.challenge = operationId;
    hat.userId = 0;
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        hat.authenticatorId =
                mEnrolledFids.empty() ? 0 : static_cast<int64_t>(mMeta.authenticatorId);
    }
    hat.authenticatorType = keymaster::HardwareAuthenticatorType::FINGERPRINT;
    hat.timestamp.milliSeconds = bootTimeMs();
    hat.mac.assign(32, 0);
    return hat;
}

ndk::ScopedAStatus Session::generateChallenge() {
    enqueueTask([this] { handleGenerateChallenge(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::revokeChallenge(int64_t challenge) {
    enqueueTask([this, challenge] { handleRevokeChallenge(challenge); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enroll(const keymaster::HardwareAuthToken& hat,
                                   std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    enqueueTask([this, hat, token] { handleEnroll(hat, token); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::authenticate(int64_t operationId,
                                         std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    enqueueTask([this, operationId, token] { handleAuthenticate(operationId, token); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::detectInteraction(std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    enqueueTask([this, token] { handleDetectInteraction(token); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enumerateEnrollments() {
    enqueueTask([this] { handleEnumerateEnrollments(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::removeEnrollments(const std::vector<int32_t>& enrollmentIds) {
    enqueueTask([this, enrollmentIds] { handleRemoveEnrollments(enrollmentIds); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::getAuthenticatorId() {
    enqueueTask([this] { handleGetAuthenticatorId(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::invalidateAuthenticatorId() {
    enqueueTask([this] { handleInvalidateAuthenticatorId(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::resetLockout(const keymaster::HardwareAuthToken& hat) {
    enqueueTask([this, hat] { handleResetLockout(hat); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::close() {
    if (mClosed.exchange(true)) {
        return ndk::ScopedAStatus::ok();
    }
    cancelActiveOperation();
    interruptTail();
    enqueueTask([this] {
        mCb->onSessionClosed();
        mShuttingDown.store(true);
        std::lock_guard<std::mutex> lock(mQueueMutex);
        mQueueCv.notify_all();
    });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerDown(int32_t, int32_t, int32_t, float, float) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerUp(int32_t) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onUiReady() {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::authenticateWithContext(
        int64_t operationId, const common::OperationContext&,
        std::shared_ptr<common::ICancellationSignal>* out) {
    return authenticate(operationId, out);
}

ndk::ScopedAStatus Session::enrollWithContext(const keymaster::HardwareAuthToken& hat,
                                              const common::OperationContext&,
                                              std::shared_ptr<common::ICancellationSignal>* out) {
    return enroll(hat, out);
}

ndk::ScopedAStatus Session::detectInteractionWithContext(
        const common::OperationContext&, std::shared_ptr<common::ICancellationSignal>* out) {
    return detectInteraction(out);
}

ndk::ScopedAStatus Session::onPointerDownWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerUpWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onContextChanged(const common::OperationContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerCancelWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::setIgnoreDisplayTouches(bool) {
    return ndk::ScopedAStatus::ok();
}

void Session::handleGenerateChallenge() {
    if (mClosed.load()) return;
    const int64_t challenge = randomNonZero64();
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        mActiveChallenges.insert(challenge);
    }
    mCb->onChallengeGenerated(challenge);
}

void Session::handleRevokeChallenge(int64_t challenge) {
    if (mClosed.load()) return;
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        mActiveChallenges.erase(challenge);
    }
    mCb->onChallengeRevoked(challenge);
}

void Session::handleEnroll(const keymaster::HardwareAuthToken& hat,
                           const std::shared_ptr<CancellationToken>& token) {
    interruptTail();
    if (mClosed.load() || token->canceled.load()) {
        mCb->onError(Error::CANCELED, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        if (static_cast<int32_t>(mEnrolledFids.size()) >= kMaxEnrollments) {
            mCb->onError(Error::NO_SPACE, 0);
            return;
        }
        if (mActiveChallenges.find(hat.challenge) == mActiveChallenges.end() || hat.mac.empty()) {
            LOG(ERROR) << "enroll rejected: invalid challenge or empty HAT";
            mCb->onError(Error::UNABLE_TO_PROCESS, 0);
            return;
        }
    }

    // the setup done at service start can leave the sensor without finger irqs after boot
    if (!mSensor->initSensor()) {
        LOG(ERROR) << "Failed to reset the sensor";
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return;
    }

    auto imgBuf = mAlgo->allocImageBuffer();
    if (!imgBuf.data) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mQueueMutex);
        mActiveToken = token;
    }

    auto agcFn = [this](const uint8_t* p, bool isFull, uint32_t* v0c, uint32_t* v20,
                        bool* needMore, bool* noFinger) {
        return mAlgo->checkAgcFrame(p, isFull, v0c, v20, needMore, noFinger);
    };

    const int32_t newFid = [this]() {
        std::lock_guard<std::mutex> lock(mStateMutex);
        return mStorage.allocateNextFid(mEnrolledFids);
    }();

    int badCount = 0;
    bool completed = false;
    bool canceled = false;
    bool timedOut = false;

    for (;;) {
        if (mClosed.load() || token->canceled.load()) {
            canceled = true;
            break;
        }

        const ppa::IrqWaitResult w = mSensor->waitForFingerDown(kEnrollTimeoutMs, token->canceled);
        if (w == ppa::IrqWaitResult::Canceled || token->canceled.load() || mClosed.load()) {
            canceled = true;
            break;
        }
        if (w == ppa::IrqWaitResult::Timeout) {
            timedOut = true;
            break;
        }
        if (w != ppa::IrqWaitResult::Irq) {
            break;
        }

        mCb->onAcquired(AcquiredInfo::START, 0);

        ppa::SileadGain usedGain;
        const ppa::CaptureStatus cap =
                mSensor->captureWithFastAgc(imgBuf.data, &usedGain, token->canceled, agcFn);
        if (cap == ppa::CaptureStatus::Canceled) {
            canceled = true;
            break;
        }
        if (cap != ppa::CaptureStatus::Ok) {
            if (cap == ppa::CaptureStatus::NoFinger) {
                mCb->onAcquired(AcquiredInfo::LIFT_TOO_SOON, 0);
            } else {
                mCb->onAcquired(AcquiredInfo::INSUFFICIENT, 0);
            }
            if (++badCount >= 20) {
                break;
            }
            if (badCount >= 2) {
                mSensor->resetLastGoodGain();
            }
            mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
            continue;
        }

        int32_t remaining = 0;
        const ppa::AlgoFrameStatus st = mAlgo->enrollAddFrame(imgBuf.data, &remaining);
        if (st == ppa::AlgoFrameStatus::DuplicateFinger) {
            mCb->onAcquired(AcquiredInfo::IMMOBILE, 0);
            mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
            continue;
        }
        if (st != ppa::AlgoFrameStatus::Ok) {
            mCb->onAcquired(mapAlgoErrorToAcquired(st), 0);
            if (++badCount >= 20) {
                break;
            }
            if (badCount >= 2) {
                mSensor->resetLastGoodGain();
            }
            mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
            continue;
        }

        badCount = 0;
        mSensor->setLastGoodGain(usedGain);
        mCb->onAcquired(AcquiredInfo::GOOD, 0);

        if (remaining == 0) {
            std::vector<uint8_t> tplBytes;
            if (!mAlgo->enrollFinish(newFid, true, &tplBytes) ||
                !mStorage.saveTemplate(newFid, tplBytes)) {
                mAlgo->enrollFinish(newFid, false, nullptr);
                break;
            }

            {
                std::lock_guard<std::mutex> lock(mStateMutex);
                mMeta.authenticatorId = static_cast<uint64_t>(randomNonZero64());
                mStorage.saveMeta(mMeta);
            }

            // Reinitialize libsl_fp_nosec cleanly after enroll to prevent residual enroll state
            // from impacting subsequent authentications.
            reloadUserDatabase(/*reinitAlgo=*/true);
            completed = true;
            mCb->onEnrollmentProgress(newFid, 0);
            mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
            break;
        }

        mCb->onEnrollmentProgress(newFid, remaining);
        mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
    }

    if (!completed) {
        mAlgo->enrollFinish(newFid, false, nullptr);
        if (canceled) {
            mCb->onError(Error::CANCELED, 0);
        } else if (timedOut) {
            mCb->onError(Error::TIMEOUT, 0);
        } else {
            mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        }
    }

    std::lock_guard<std::mutex> lock(mQueueMutex);
    mActiveToken.reset();
}

void Session::handleAuthenticate(int64_t operationId,
                                 const std::shared_ptr<CancellationToken>& token) {
    interruptTail();
    if (mClosed.load() || token->canceled.load()) {
        mCb->onError(Error::CANCELED, 0);
        return;
    }

    if (checkLockoutBeforeAuth()) {
        return;
    }

    if (mAlgo->templateCount() <= 0) {
        LOG(WARNING) << "authenticate called with 0 enrolled templates";
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return;
    }

    // the setup done at service start can leave the sensor without finger irqs after boot
    if (!mSensor->initSensor()) {
        LOG(ERROR) << "Failed to reset the sensor";
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return;
    }

    auto imgBuf = mAlgo->allocImageBuffer();
    if (!imgBuf.data) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mQueueMutex);
        mActiveToken = token;
    }

    auto agcFn = [this](const uint8_t* p, bool isFull, uint32_t* v0c, uint32_t* v20,
                        bool* needMore, bool* noFinger) {
        return mAlgo->checkAgcFrame(p, isFull, v0c, v20, needMore, noFinger);
    };

    bool authenticated = false;
    bool canceled = false;

    for (;;) {
        if (mClosed.load() || token->canceled.load()) {
            canceled = true;
            break;
        }

        const ppa::IrqWaitResult w = mSensor->waitForFingerDown(0, token->canceled);
        if (w == ppa::IrqWaitResult::Canceled || token->canceled.load() || mClosed.load()) {
            canceled = true;
            break;
        }
        if (w != ppa::IrqWaitResult::Irq) {
            break;
        }

        // Parallel screen wake: notify framework immediately on IRQ before SPI capture.
        mCb->onAcquired(AcquiredInfo::START, 0);

        bool matchedThisPress = false;
        bool triedMatch = false;
        bool badImage = false;
        ppa::AlgoFrameStatus lastQuality = ppa::AlgoFrameStatus::QualityFailed;
        ppa::SileadGain matchedGain;
        int32_t matchedFid = 0;
        int matches = 0;

        for (int attempt = 0;
             attempt < kAuthMaxCapturesPerPress && matches < kAuthMaxAttemptsPerPress; ++attempt) {
            if (mClosed.load() || token->canceled.load()) {
                canceled = true;
                break;
            }
            if (attempt > 0 && !mSensor->isFingerPresent()) {
                break;
            }

            ppa::SileadGain usedGain;
            const ppa::CaptureStatus cap =
                    mSensor->captureWithFastAgc(imgBuf.data, &usedGain, token->canceled, agcFn);
            if (cap == ppa::CaptureStatus::Canceled) {
                canceled = true;
                break;
            }
            if (cap != ppa::CaptureStatus::Ok) {
                if (cap == ppa::CaptureStatus::NoFinger) {
                    break;
                }
                continue;
            }

            int32_t fid = 0;
            const ppa::AlgoFrameStatus ar = mAlgo->authenticateFrame(imgBuf.data, &fid);
            if (ar == ppa::AlgoFrameStatus::Ok && fid != 0) {
                matchedThisPress = true;
                matchedFid = fid;
                matchedGain = usedGain;
                break;
            }
            // a lifting finger gives a washed out frame; that is not a wrong finger
            if (ar == ppa::AlgoFrameStatus::QualityFailed ||
                ar == ppa::AlgoFrameStatus::CoverageFailed ||
                ar == ppa::AlgoFrameStatus::QualityCoverageFailed) {
                badImage = true;
                lastQuality = ar;
                continue;
            }
            triedMatch = true;
            ++matches;
        }

        if (canceled) {
            break;
        }

        if (matchedThisPress) {
            bool metaChanged = false;
            clearLockoutInMemory(&metaChanged);
            const keymaster::HardwareAuthToken hat = buildAuthToken(operationId);

            mCb->onAcquired(AcquiredInfo::GOOD, 0);
            mCb->onAuthenticationSucceeded(matchedFid, hat);
            mCb->onLockoutCleared();

            authenticated = true;
            launchPostUnlockTail(matchedFid, matchedGain, metaChanged);
            break;
        }

        if (triedMatch) {
            mCb->onAcquired(AcquiredInfo::GOOD, 0);
            mCb->onAuthenticationFailed();
            recordAuthFailure();
            if (checkLockoutBeforeAuth()) {
                break;
            }
        } else if (badImage) {
            mCb->onAcquired(mapAlgoErrorToAcquired(lastQuality), 0);
        } else {
            mSensor->resetLastGoodGain();
            mCb->onAcquired(AcquiredInfo::INSUFFICIENT, 0);
        }

        const ppa::IrqWaitResult up = mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
        if (up == ppa::IrqWaitResult::Canceled || token->canceled.load() || mClosed.load()) {
            canceled = true;
            break;
        }
    }

    if (!authenticated && canceled) {
        mCb->onError(Error::CANCELED, 0);
    }

    std::lock_guard<std::mutex> lock(mQueueMutex);
    mActiveToken.reset();
}

void Session::handleDetectInteraction(const std::shared_ptr<CancellationToken>& token) {
    interruptTail();
    if (mClosed.load() || token->canceled.load()) {
        mCb->onError(Error::CANCELED, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mQueueMutex);
        mActiveToken = token;
    }

    auto imgBuf = mAlgo->allocImageBuffer();
    auto agcFn = [this](const uint8_t* p, bool isFull, uint32_t* v0c, uint32_t* v20,
                        bool* needMore, bool* noFinger) {
        return mAlgo->checkAgcFrame(p, isFull, v0c, v20, needMore, noFinger);
    };

    // a stuck-high irq line reports a finger on every arm; each detect wakes the screen
    bool detected = false;
    ppa::IrqWaitResult w = ppa::IrqWaitResult::Error;
    while (imgBuf.data && !token->canceled.load() && !mClosed.load()) {
        w = mSensor->waitForFingerDown(0, token->canceled);
        if (w != ppa::IrqWaitResult::Irq || token->canceled.load() || mClosed.load()) {
            break;
        }
        ppa::SileadGain usedGain;
        const ppa::CaptureStatus cap =
                mSensor->captureWithFastAgc(imgBuf.data, &usedGain, token->canceled, agcFn);
        if (cap == ppa::CaptureStatus::Canceled) {
            break;
        }
        if (cap == ppa::CaptureStatus::Ok) {
            detected = true;
            break;
        }
        LOG(WARNING) << "detect irq without finger, rearming";
        mSensor->waitForFingerUp(kFingerUpWaitMs, token->canceled);
        for (int i = 0; i < 10 && !token->canceled.load() && !mClosed.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    if (detected) {
        mCb->onAcquired(AcquiredInfo::START, 0);
        mCb->onAcquired(AcquiredInfo::GOOD, 0);
        mCb->onInteractionDetected();
        launchPostUnlockTail(0, mSensor->lastGoodGain(), false);
    } else if (w == ppa::IrqWaitResult::Canceled || token->canceled.load() || mClosed.load()) {
        mCb->onError(Error::CANCELED, 0);
    } else {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
    }

    std::lock_guard<std::mutex> lock(mQueueMutex);
    mActiveToken.reset();
}

void Session::handleEnumerateEnrollments() {
    interruptTail();
    if (mClosed.load()) return;

    std::vector<int32_t> fids;
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        fids = mEnrolledFids;
    }
    mCb->onEnrollmentsEnumerated(fids);
}

void Session::handleRemoveEnrollments(const std::vector<int32_t>& enrollmentIds) {
    interruptTail();
    if (mClosed.load()) return;

    std::vector<int32_t> removed;
    for (int32_t fid : enrollmentIds) {
        mAlgo->removeTemplate(fid);
        mStorage.removeTemplate(fid);
        removed.push_back(fid);
    }

    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        for (int32_t fid : removed) {
            mEnrolledFids.erase(std::remove(mEnrolledFids.begin(), mEnrolledFids.end(), fid),
                                mEnrolledFids.end());
        }
        if (mEnrolledFids.empty()) {
            mMeta.authenticatorId = 0;
            mStorage.saveMeta(mMeta);
        }
    }
    mCb->onEnrollmentsRemoved(removed);
}

void Session::handleGetAuthenticatorId() {
    if (mClosed.load()) return;
    int64_t id = 0;
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        id = mEnrolledFids.empty() ? 0 : static_cast<int64_t>(mMeta.authenticatorId);
    }
    mCb->onAuthenticatorIdRetrieved(id);
}

void Session::handleInvalidateAuthenticatorId() {
    if (mClosed.load()) return;
    int64_t newId = 0;
    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        if (!mEnrolledFids.empty()) {
            mMeta.authenticatorId = static_cast<uint64_t>(randomNonZero64());
            mStorage.saveMeta(mMeta);
            newId = static_cast<int64_t>(mMeta.authenticatorId);
        }
    }
    mCb->onAuthenticatorIdInvalidated(newId);
}

void Session::handleResetLockout(const keymaster::HardwareAuthToken& hat) {
    if (mClosed.load()) return;
    if (hat.mac.empty()) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mStateMutex);
        mMeta.failedAttempts = 0;
        mMeta.lockoutUntilBootMs = 0;
        mMeta.permanentLockout = false;
        mStorage.saveMeta(mMeta);
    }
    mCb->onLockoutCleared();
}

}  // namespace aidl::android::hardware::biometrics::fingerprint
