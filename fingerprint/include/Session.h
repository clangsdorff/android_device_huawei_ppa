#pragma once

#include "SileadAlgo.h"
#include "SileadSensor.h"
#include "SileadStorage.h"

#include <aidl/android/hardware/biometrics/common/BnCancellationSignal.h>
#include <aidl/android/hardware/biometrics/fingerprint/BnSession.h>
#include <aidl/android/hardware/biometrics/fingerprint/ISessionCallback.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint {

namespace common = aidl::android::hardware::biometrics::common;
namespace keymaster = aidl::android::hardware::keymaster;

class Session : public BnSession {
  public:
    Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb,
            ppa::SileadSensor* sensor, ppa::SileadAlgo* algo);
    ~Session() override;

    void linkToDeath(AIBinder* binder);
    bool isClosed() const { return mClosed.load(); }

    ndk::ScopedAStatus generateChallenge() override;
    ndk::ScopedAStatus revokeChallenge(int64_t challenge) override;
    ndk::ScopedAStatus enroll(const keymaster::HardwareAuthToken& hat,
                              std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus authenticate(int64_t operationId,
                                    std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus detectInteraction(
            std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus enumerateEnrollments() override;
    ndk::ScopedAStatus removeEnrollments(const std::vector<int32_t>& enrollmentIds) override;
    ndk::ScopedAStatus getAuthenticatorId() override;
    ndk::ScopedAStatus invalidateAuthenticatorId() override;
    ndk::ScopedAStatus resetLockout(const keymaster::HardwareAuthToken& hat) override;
    ndk::ScopedAStatus close() override;

    ndk::ScopedAStatus onPointerDown(int32_t pointerId, int32_t x, int32_t y, float minor,
                                     float major) override;
    ndk::ScopedAStatus onPointerUp(int32_t pointerId) override;
    ndk::ScopedAStatus onUiReady() override;
    ndk::ScopedAStatus authenticateWithContext(
            int64_t operationId, const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus enrollWithContext(
            const keymaster::HardwareAuthToken& hat, const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus detectInteractionWithContext(
            const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* out) override;
    ndk::ScopedAStatus onPointerDownWithContext(const PointerContext& context) override;
    ndk::ScopedAStatus onPointerUpWithContext(const PointerContext& context) override;
    ndk::ScopedAStatus onContextChanged(const common::OperationContext& context) override;
    ndk::ScopedAStatus onPointerCancelWithContext(const PointerContext& context) override;
    ndk::ScopedAStatus setIgnoreDisplayTouches(bool shouldIgnore) override;

  private:
    struct CancellationToken {
        std::atomic<bool> canceled{false};
    };

    class CancellationSignalImpl : public common::BnCancellationSignal {
      public:
        CancellationSignalImpl(std::weak_ptr<Session> session,
                               std::shared_ptr<CancellationToken> token)
            : mSession(std::move(session)), mToken(std::move(token)) {}

        ndk::ScopedAStatus cancel() override;

      private:
        std::weak_ptr<Session> mSession;
        std::shared_ptr<CancellationToken> mToken;
    };

    struct DeathCookie {
        std::weak_ptr<Session> session;
    };

    static void onClientDeath(void* cookie);
    static void onDeathUnlinked(void* cookie);

    void workerLoop();
    void enqueueTask(std::function<void()> task);
    void cancelActiveOperation();

    void launchPostUnlockTail(int32_t matchedFid, ppa::SileadGain matchedGain, bool persistMeta);
    void interruptTail();

    void handleGenerateChallenge();
    void handleRevokeChallenge(int64_t challenge);
    void handleEnroll(const keymaster::HardwareAuthToken& hat,
                      const std::shared_ptr<CancellationToken>& token);
    void handleAuthenticate(int64_t operationId, const std::shared_ptr<CancellationToken>& token);
    void handleDetectInteraction(const std::shared_ptr<CancellationToken>& token);
    void handleEnumerateEnrollments();
    void handleRemoveEnrollments(const std::vector<int32_t>& enrollmentIds);
    void handleGetAuthenticatorId();
    void handleInvalidateAuthenticatorId();
    void handleResetLockout(const keymaster::HardwareAuthToken& hat);

    bool checkLockoutBeforeAuth();
    void recordAuthFailure();
    void clearLockoutInMemory(bool* outWasLockedOrFailed);
    keymaster::HardwareAuthToken buildAuthToken(int64_t operationId) const;
    void reloadUserDatabase(bool reinitAlgo = false);

    std::shared_ptr<ISessionCallback> mCb;
    ppa::SileadSensor* mSensor;
    ppa::SileadAlgo* mAlgo;
    ppa::SileadStorage mStorage;

    std::atomic<bool> mClosed{false};
    std::atomic<bool> mShuttingDown{false};

    std::mutex mQueueMutex;
    std::condition_variable mQueueCv;
    std::deque<std::function<void()>> mQueue;
    std::shared_ptr<CancellationToken> mActiveToken;
    std::thread mWorkerThread;

    std::mutex mTailMutex;
    std::atomic<bool> mTailCancel{false};
    std::thread mTailThread;

    mutable std::mutex mStateMutex;
    std::unordered_set<int64_t> mActiveChallenges;
    ppa::UserMeta mMeta;
    std::vector<int32_t> mEnrolledFids;

    AIBinder_DeathRecipient* mDeathRecipient = nullptr;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint
