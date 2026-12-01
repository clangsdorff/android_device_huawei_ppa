#define LOG_TAG "FingerprintSession"

#include "Session.h"

#include <android-base/logging.h>
#include <time.h>

namespace aidl::android::hardware::biometrics::fingerprint {
namespace {

int64_t bootTimeMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL +
           static_cast<int64_t>(ts.tv_nsec / 1000000LL);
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

}  // namespace aidl::android::hardware::biometrics::fingerprint
