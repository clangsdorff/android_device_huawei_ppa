#pragma once

#include "algo/SileadAlgo.h"
#include "hw/SileadSensor.h"
#include "session/CancellationToken.h"
#include "session/LockoutTracker.h"
#include "session/WorkerQueue.h"
#include "storage/UserStore.h"

#include <aidl/android/hardware/biometrics/fingerprint/ISessionCallback.h>
#include <aidl/android/hardware/keymaster/HardwareAuthToken.h>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_set>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

namespace keymaster = aidl::android::hardware::keymaster;

struct PostUnlockWork {
    int32_t matchedFid = 0;
    SileadGain gain;
    bool persistMeta = false;
    bool waitFingerUp = true;
};

// All methods are called sequentially on the Session worker thread (except initial load).
class OperationRunner {
  public:
    static constexpr int32_t kMaxEnrollments = 5;

    OperationRunner(int32_t userId, std::shared_ptr<ISessionCallback> cb, SileadSensor* sensor,
                    SileadAlgo* algo);

    void reloadDatabase(bool reinitAlgo = false);

    void generateChallenge();
    void revokeChallenge(int64_t challenge);
    void enroll(const keymaster::HardwareAuthToken& hat, CancellationToken& token);
    std::optional<PostUnlockWork> authenticate(int64_t operationId, CancellationToken& token);
    std::optional<PostUnlockWork> detectInteraction(CancellationToken& token);
    void finishPostUnlock(const PostUnlockWork& work, WorkerQueue& worker);

    void enumerateEnrollments();
    void removeEnrollments(const std::vector<int32_t>& enrollmentIds);
    void getAuthenticatorId();
    void invalidateAuthenticatorId();
    void resetLockout(const keymaster::HardwareAuthToken& hat);

  private:
    enum class PressOutcome {
        Matched,
        Mismatch,
        BadImage,
        NoGoodCapture,
        Canceled,
    };

    struct PressResult {
        PressOutcome outcome = PressOutcome::NoGoodCapture;
        int32_t matchedFid = 0;
        SileadGain matchedGain;
        AlgoFrameStatus lastQuality = AlgoFrameStatus::QualityFailed;
        bool fingerGone = false;
    };

    AgcEvaluator makeAgcEvaluator();
    PressResult evaluateAuthPress(uint8_t* imgBuf, const CancellationToken& token);
    bool checkLockoutBeforeAuth();
    void persistMeta();
    keymaster::HardwareAuthToken buildAuthToken(int64_t operationId) const;

    std::shared_ptr<ISessionCallback> mCb;
    SileadSensor* mSensor;
    SileadAlgo* mAlgo;
    UserStore mStore;
    LockoutTracker mLockout;

    std::unordered_set<int64_t> mActiveChallenges;
    uint64_t mAuthenticatorId = 0;
    int64_t mSecureUserId = 0;
    std::vector<int32_t> mEnrolledFids;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
