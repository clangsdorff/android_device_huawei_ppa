/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "algo/SileadAlgo.h"
#include "hw/PowerKeyMonitor.h"
#include "hw/SileadSensor.h"
#include "session/CancellationToken.h"
#include "session/LockoutTracker.h"
#include "session/WorkerQueue.h"
#include "storage/UserStore.h"

#include <aidl/android/hardware/biometrics/fingerprint/ISessionCallback.h>
#include <aidl/android/hardware/keymaster/HardwareAuthToken.h>
#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_set>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

namespace keymaster = aidl::android::hardware::keymaster;

struct PostUnlockWork {
    int32_t matchedFid = 0;
};

// All methods are called sequentially on the Session worker thread (except initial load).
class OperationRunner {
  public:
    static constexpr int32_t kMaxEnrollments = 5;

    OperationRunner(int32_t userId, std::shared_ptr<ISessionCallback> cb, SileadSensor* sensor,
                    SileadAlgo* algo, const PowerKeyMonitor* powerKeys);

    void loadDatabase();

    void generateChallenge();
    void revokeChallenge(int64_t challenge);
    std::optional<PostUnlockWork> enroll(const keymaster::HardwareAuthToken& hat,
                                         CancellationToken& token);
    std::optional<PostUnlockWork> authenticate(int64_t operationId, CancellationToken& token);
    std::optional<PostUnlockWork> detectInteraction(CancellationToken& token);
    void finishPostUnlock(const PostUnlockWork& work, WorkerQueue& worker);

    void enumerateEnrollments();
    void removeEnrollments(const std::vector<int32_t>& enrollmentIds);
    void getAuthenticatorId();
    void invalidateAuthenticatorId();
    void resetLockout(const keymaster::HardwareAuthToken& hat);

    std::optional<std::chrono::milliseconds> onIdle();
    // Writes what a successful authentication left for later.
    void flushPending();

  private:
    enum class PressOutcome {
        Matched,
        Mismatch,
        BadImage,
        // No finger evidence (bare-plate IRQ or a tap gone before capture): stay silent.
        NoFinger,
        Canceled,
    };

    struct PressResult {
        PressOutcome outcome = PressOutcome::NoFinger;
        int32_t matchedFid = 0;
        SileadGain gain;
        AlgoFrameStatus lastQuality = AlgoFrameStatus::QualityFailed;
        bool fingerGone = false;
        int32_t coverage = -1;
        int32_t quality = -1;
        int32_t captures = 0;
        bool usedAgc = false;
    };

    // The sensor can stop raising down IRQs during one long armed wait; re-init it after
    // this much silence and back off while the device stays untouched so reset baseline IRQs
    // do not wake the AP every minute.
    static constexpr int64_t kIdleSilenceReinitMs = 60000;

    struct ListenState {
        explicit ListenState(SileadSensor* sensor) : awake(sensor->acquireWakelock()) {}

        void touched() {
            phantoms = 0;
            idleSilenceMs = kIdleSilenceReinitMs;
            lastReinitMs = 0;
        }

        SileadDevice::ScopedWakelock awake;
        AlgoImageBuffer frame;
        // The finger was already down when the sensor got armed.
        bool presentAtArm = false;
        int64_t lastIrqMs = 0;
        int64_t contactSinceMs = 0;
        int32_t phantoms = 0;
        int64_t lastPhantomMs = 0;
        int64_t idleSilenceMs = kIdleSilenceReinitMs;
        int64_t lastReinitMs = 0;
    };

    AgcEvaluator makeAgcEvaluator();
    PressResult evaluateAuthPress(uint8_t* imgBuf, const CancellationToken& token);
    // Returns false after it reported the error.
    bool prepareListening(ListenState* listen);
    // Returns false after it reported why listening ended.
    bool waitForTouch(ListenState* listen, CancellationToken& token);
    bool skipScreenOffPress(ListenState* listen, const CancellationToken& token);
    bool isFingerOnSensor(ListenState* listen, const CancellationToken& token);
    // Gives up after one round unless untilGone is set.
    void waitForLift(ListenState* listen, const CancellationToken& token, bool untilGone);
    bool reinitSilentSensor(int64_t silenceMs, CancellationToken& token);
    IrqWaitResult waitForEnrollTouch(ListenState* listen, CancellationToken& token);
    void backoffAfterPhantom(ListenState* listen, const CancellationToken& token,
                             std::chrono::milliseconds extraDelay = {});
    void reloadTemplates(bool reinitAlgo);
    bool checkLockoutBeforeAuth();
    LockoutStatus pollLockout();
    void persistMeta();
    keymaster::HardwareAuthToken buildAuthToken(int64_t operationId) const;

    std::shared_ptr<ISessionCallback> mCb;
    SileadSensor* mSensor;
    SileadAlgo* mAlgo;
    const PowerKeyMonitor* mPowerKeys;
    UserStore mStore;
    LockoutTracker mLockout;
    bool mLockPressResting = false;

    std::unordered_set<int64_t> mActiveChallenges;
    uint64_t mAuthenticatorId = 0;
    int64_t mSecureUserId = 0;
    std::vector<int32_t> mEnrolledFids;

    std::optional<StoredTemplate> mPendingTemplate;
    bool mMetaDirty = false;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
