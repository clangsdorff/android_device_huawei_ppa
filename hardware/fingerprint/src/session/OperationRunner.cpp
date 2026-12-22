/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "FingerprintOps"

#include "session/OperationRunner.h"

#include <android-base/logging.h>
#include <algorithm>
#include <chrono>
#include <ios>
#include <limits>
#include <random>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {
namespace {

constexpr int64_t kEnrollTimeoutMs = 120000;
// The user is actively touching during enroll, so a short silence already means a stuck sensor.
constexpr uint32_t kEnrollSilenceReinitMs = 4000;
constexpr uint32_t kFingerUpWaitMs = 3000;
constexpr int32_t kEnrollMaxBadFrames = 20;
constexpr int32_t kAuthMaxAttemptsPerPress = 3;
constexpr int32_t kAuthMaxCapturesPerPress = 4;
constexpr std::chrono::milliseconds kDetectRearmDelay{1000};
constexpr int64_t kSensorReinitIntervalMs = 60000;
constexpr int64_t kIdleSilenceReinitMaxMs = 1800000;
constexpr int64_t kPostReinitPhantomWindowMs = 2000;
constexpr int64_t kPhantomBurstGapMs = 3000;
constexpr int32_t kPhantomBackoffSteps = 5;
constexpr int32_t kPhantomReinitCount = 10;
constexpr std::chrono::milliseconds kReinitRetryDelay{100};
// A finger still resting on the key after a screen-off press is the same press.
constexpr int64_t kScreenOffPressRestWindowMs = 3000;
// Past this a resting finger only gets polled while something else keeps the AP awake.
constexpr int64_t kRestAwakeMs = 10000;
constexpr uint32_t kRestPollMs = 250;
// Thread waits do not advance in suspend, so recheck a timed lockout soon after resume.
constexpr std::chrono::milliseconds kLockoutPollInterval{1000};
constexpr int32_t kQualityTh = 20;
constexpr int32_t kCoverageTh = 60;

int64_t randomNonZero64() {
    std::random_device rd;
    std::mt19937_64 gen((static_cast<uint64_t>(rd()) << 32) ^ static_cast<uint64_t>(rd()));
    int64_t v = 0;
    while (v == 0) {
        v = static_cast<int64_t>(gen());
    }
    return v;
}

bool isQualityIssue(AlgoFrameStatus st) {
    return st == AlgoFrameStatus::QualityFailed || st == AlgoFrameStatus::CoverageFailed ||
           st == AlgoFrameStatus::QualityCoverageFailed;
}

AcquiredInfo mapAlgoErrorToAcquired(AlgoFrameStatus st) {
    switch (st) {
        case AlgoFrameStatus::CoverageFailed:
        case AlgoFrameStatus::QualityCoverageFailed:
            return AcquiredInfo::PARTIAL;
        case AlgoFrameStatus::SameArea:
            return AcquiredInfo::IMMOBILE;
        case AlgoFrameStatus::QualityFailed:
        default:
            return AcquiredInfo::INSUFFICIENT;
    }
}

}  // namespace

OperationRunner::OperationRunner(int32_t userId, std::shared_ptr<ISessionCallback> cb,
                                 SileadSensor* sensor, SileadAlgo* algo,
                                 const PowerKeyMonitor* powerKeys)
    : mCb(std::move(cb)), mSensor(sensor), mAlgo(algo), mPowerKeys(powerKeys), mStore(userId) {}

AgcEvaluator OperationRunner::makeAgcEvaluator() {
    return [this](const uint8_t* buf, bool isFull, SileadGain* gain) {
        return mAlgo->checkAgcFrame(buf, isFull, gain);
    };
}

void OperationRunner::persistMeta() {
    UserMeta meta;
    meta.authenticatorId = mAuthenticatorId;
    meta.secureUserId = mSecureUserId;
    meta.failedAttempts = mLockout.failedAttempts();
    meta.permanentLockout = mLockout.isPermanent();
    meta.lockoutUntilBootMs = mLockout.lockoutUntilMs();
    mStore.saveMeta(meta);
    mMetaDirty = false;
}

void OperationRunner::flushPending() {
    if (mPendingTemplate) {
        if (!mStore.saveTemplate(mPendingTemplate->fid, mPendingTemplate->data)) {
            LOG(WARNING) << "Template update write failed for fid=" << mPendingTemplate->fid;
        }
        mPendingTemplate.reset();
    }
    if (mMetaDirty) {
        persistMeta();
    }
}

void OperationRunner::reloadTemplates(bool reinitAlgo) {
    flushPending();
    const auto templates = mStore.loadAllTemplates();

    if (!reinitAlgo && mAlgo->isReady()) {
        mAlgo->clearTemplates();
    } else if (!mAlgo->reinit()) {
        LOG(ERROR) << "Failed to reinitialize SileadAlgo";
    }

    mEnrolledFids.clear();
    for (const auto& tpl : templates) {
        // Without the algo keep the stored fingers listed, the framework deletes missing ones.
        if (!mAlgo->isReady() || mAlgo->loadTemplate(tpl.fid, tpl.data)) {
            mEnrolledFids.push_back(tpl.fid);
        }
    }
}

void OperationRunner::loadDatabase() {
    reloadTemplates(/*reinitAlgo=*/false);
    mStore.purgeRemovedUsers();

    UserMeta meta;
    const bool loaded = mStore.loadMeta(&meta);
    mAuthenticatorId = meta.authenticatorId;
    mSecureUserId = meta.secureUserId;
    mLockout.load(meta.failedAttempts, meta.permanentLockout, meta.lockoutUntilBootMs);

    bool needSave = !loaded;
    if (!mEnrolledFids.empty() && mAuthenticatorId == 0) {
        mAuthenticatorId = static_cast<uint64_t>(randomNonZero64());
        needSave = true;
    }
    if (needSave) {
        persistMeta();
    }
}

LockoutStatus OperationRunner::pollLockout() {
    const LockoutStatus st = mLockout.check();
    if (st.expiredNow) {
        persistMeta();
        mCb->onLockoutCleared();
    }
    return st;
}

std::optional<std::chrono::milliseconds> OperationRunner::onIdle() {
    flushPending();
    const LockoutStatus st = pollLockout();
    if (st.mode != LockoutMode::Timed) {
        return std::nullopt;
    }
    return std::min(std::chrono::milliseconds(st.remainingMs), kLockoutPollInterval);
}

bool OperationRunner::checkLockoutBeforeAuth() {
    const LockoutStatus st = pollLockout();
    if (st.mode == LockoutMode::Permanent) {
        mCb->onLockoutPermanent();
        return true;
    }
    if (st.mode == LockoutMode::Timed) {
        mCb->onLockoutTimed(st.remainingMs);
        return true;
    }
    return false;
}

keymaster::HardwareAuthToken OperationRunner::buildAuthToken(int64_t operationId) const {
    keymaster::HardwareAuthToken hat;
    hat.challenge = operationId;
    hat.userId = mSecureUserId;
    hat.authenticatorId = mEnrolledFids.empty() ? 0 : static_cast<int64_t>(mAuthenticatorId);
    hat.authenticatorType = keymaster::HardwareAuthenticatorType::FINGERPRINT;
    hat.timestamp.milliSeconds = LockoutTracker::bootTimeMs();
    hat.mac.assign(32, 0);
    return hat;
}

void OperationRunner::generateChallenge() {
    const int64_t challenge = randomNonZero64();
    mActiveChallenges.insert(challenge);
    mCb->onChallengeGenerated(challenge);
}

void OperationRunner::revokeChallenge(int64_t challenge) {
    mActiveChallenges.erase(challenge);
    mCb->onChallengeRevoked(challenge);
}

IrqWaitResult OperationRunner::waitForEnrollTouch(ListenState* listen, CancellationToken& token) {
    const int64_t deadlineMs = LockoutTracker::bootTimeMs() + kEnrollTimeoutMs;
    for (;;) {
        const IrqWaitResult w =
                mSensor->waitForFingerDown(kEnrollSilenceReinitMs, token.flag(), &listen->awake);
        if (w != IrqWaitResult::Timeout || LockoutTracker::bootTimeMs() >= deadlineMs) {
            return w;
        }
        if (!reinitSilentSensor(kEnrollSilenceReinitMs, token)) {
            return token.isCanceled() ? IrqWaitResult::Canceled : IrqWaitResult::Error;
        }
    }
}

std::optional<PostUnlockWork> OperationRunner::enroll(const keymaster::HardwareAuthToken& hat,
                                                      CancellationToken& token) {
    if (token.isCanceled()) {
        mCb->onError(Error::CANCELED, 0);
        return std::nullopt;
    }
    if (static_cast<int32_t>(mEnrolledFids.size()) >= kMaxEnrollments) {
        mCb->onError(Error::NO_SPACE, 0);
        return std::nullopt;
    }
    if (mActiveChallenges.find(hat.challenge) == mActiveChallenges.end() || hat.mac.empty()) {
        LOG(ERROR) << "enroll rejected: invalid challenge or empty HAT";
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return std::nullopt;
    }

    ListenState listen(mSensor);
    // Boot-time setup alone can leave the sensor silent; re-init before waiting for IRQs.
    if (!mSensor->initSensor()) {
        LOG(ERROR) << "Failed to reset sensor before enroll";
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return std::nullopt;
    }

    listen.frame = mAlgo->allocImageBuffer();
    if (!listen.frame) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return std::nullopt;
    }

    const int32_t newFid = UserStore::allocateNextFid(mEnrolledFids);
    if (newFid <= 0) {
        mCb->onError(Error::NO_SPACE, 0);
        return std::nullopt;
    }

    const AgcEvaluator agc = makeAgcEvaluator();
    int32_t badCount = 0;
    Error failError = Error::UNABLE_TO_PROCESS;
    bool framesAdded = false;

    for (;;) {
        if (token.isCanceled()) {
            failError = Error::CANCELED;
            break;
        }

        const IrqWaitResult w = waitForEnrollTouch(&listen, token);
        if (w == IrqWaitResult::Canceled || token.isCanceled()) {
            failError = Error::CANCELED;
            break;
        }
        if (w == IrqWaitResult::Timeout) {
            failError = Error::TIMEOUT;
            break;
        }
        if (w != IrqWaitResult::Irq) {
            failError = Error::HW_UNAVAILABLE;
            break;
        }

        listen.lastIrqMs = LockoutTracker::bootTimeMs();
        mCb->onAcquired(AcquiredInfo::START, 0);

        mAlgo->resetAgcState();
        const CaptureResult cap = mSensor->captureWithFastAgc(listen.frame.data(), token.flag(),
                                                              agc, /*tryDirectFull=*/false);
        if (cap.status == CaptureStatus::Canceled || token.isCanceled()) {
            failError = Error::CANCELED;
            break;
        }
        if (cap.status != CaptureStatus::Ok) {
            mAlgo->resetAgcState();
            const bool noFinger = cap.status == CaptureStatus::NoFinger;
            if (!noFinger) {
                LOG(WARNING) << "enroll capture failed: status=" << static_cast<int>(cap.status);
            }
            if (noFinger && mSensor->initializedWithin(kPostReinitPhantomWindowMs)) {
                backoffAfterPhantom(&listen, token);
                continue;
            }
            mCb->onAcquired(noFinger ? AcquiredInfo::LIFT_TOO_SOON : AcquiredInfo::INSUFFICIENT, 0);
            if (++badCount >= kEnrollMaxBadFrames) {
                break;
            }
            if (badCount >= 2) {
                mSensor->resetLastGoodGain();
            }
            mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag());
            continue;
        }

        const EnrollStepResult step = mAlgo->enrollAddFrame(listen.frame.data());
        framesAdded = true;
        if (step.status == AlgoFrameStatus::DuplicateFinger) {
            mCb->onAcquired(AcquiredInfo::IMMOBILE, 0);
            mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag());
            continue;
        }
        if (step.status != AlgoFrameStatus::Ok) {
            mCb->onAcquired(mapAlgoErrorToAcquired(step.status), 0);
            if (++badCount >= kEnrollMaxBadFrames) {
                break;
            }
            if (badCount >= 2) {
                mSensor->resetLastGoodGain();
            }
            mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag());
            continue;
        }

        badCount = 0;
        listen.touched();
        mSensor->setLastGoodGain(cap.gain);
        mCb->onAcquired(AcquiredInfo::GOOD, 0);

        if (step.remaining == 0) {
            std::vector<uint8_t> tplBytes;
            if (!mAlgo->enrollFinish(newFid, true, &tplBytes)) {
                break;
            }
            if (!mStore.saveTemplate(newFid, tplBytes)) {
                break;
            }

            mAuthenticatorId = static_cast<uint64_t>(randomNonZero64());
            if (hat.userId != 0) {
                mSecureUserId = hat.userId;
            }
            persistMeta();
            // libsl_fp_nosec leaves residual enroll state that breaks subsequent auth without reinit.
            reloadTemplates(/*reinitAlgo=*/true);
            mCb->onEnrollmentProgress(newFid, 0);
            return PostUnlockWork{};
        }

        mCb->onEnrollmentProgress(newFid, step.remaining);
        mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag());
    }

    mAlgo->enrollFinish(newFid, false, nullptr);
    mCb->onError(failError, 0);
    if (framesAdded) {
        reloadTemplates(/*reinitAlgo=*/true);
    }
    return std::nullopt;
}

OperationRunner::PressResult OperationRunner::evaluateAuthPress(uint8_t* imgBuf,
                                                                const CancellationToken& token) {
    const AgcEvaluator agc = makeAgcEvaluator();
    PressResult res;
    bool triedMatch = false;
    bool badImage = false;
    int32_t matches = 0;
    bool hasSeedGain = false;
    SileadGain seedGain;
    bool retryDirect = false;

    for (int32_t attempt = 0;
         attempt < kAuthMaxCapturesPerPress && matches < kAuthMaxAttemptsPerPress; ++attempt) {
        if (token.isCanceled()) {
            res.outcome = PressOutcome::Canceled;
            return res;
        }

        // First capture tries a direct full frame at the last converged gain so short taps
        // finish before finger lift. Later retries run FineTune AGC for current skin/pressure.
        const bool tryDirect = attempt == 0 || retryDirect;
        retryDirect = false;
        mAlgo->resetAgcState();
        const CaptureResult cap =
                mSensor->captureWithFastAgc(imgBuf, token.flag(), agc, tryDirect,
                                            hasSeedGain ? &seedGain : nullptr);
        ++res.captures;
        res.usedAgc = res.usedAgc || cap.usedAgc;
        res.gain = cap.gain;
        if (cap.status == CaptureStatus::Canceled || token.isCanceled()) {
            mAlgo->resetAgcState();
            res.outcome = PressOutcome::Canceled;
            return res;
        }
        if (cap.status != CaptureStatus::Ok) {
            mAlgo->resetAgcState();
            if (cap.status == CaptureStatus::NoFinger) {
                res.fingerGone = true;
                break;
            }
            LOG(WARNING) << "auth capture failed: status=" << static_cast<int>(cap.status);
            continue;
        }
        seedGain = cap.gain;
        hasSeedGain = true;

        const AuthResult ar = mAlgo->authenticateFrame(imgBuf);
        res.coverage = ar.coverage;
        res.quality = ar.quality;
        if (ar.status == AlgoFrameStatus::Ok && ar.matchedFid != 0) {
            res.outcome = PressOutcome::Matched;
            res.matchedFid = ar.matchedFid;
            return res;
        }
        if (ar.status == AlgoFrameStatus::NoFinger) {
            mAlgo->resetAgcState();
            res.fingerGone = true;
            break;
        }
        // Only cache gain from a well-covered, sharp frame so partial/blurry taps do not drift it.
        if (ar.coverage >= kCoverageTh && ar.quality >= kQualityTh) {
            mSensor->setLastGoodGain(cap.gain);
        }
        // The exposure was right, only the placement was not: repeat once without AGC.
        retryDirect = attempt == 0 && cap.wellExposed &&
                      (ar.status == AlgoFrameStatus::Mismatch ||
                       ar.status == AlgoFrameStatus::CoverageFailed);
        if (isQualityIssue(ar.status)) {
            badImage = true;
            res.lastQuality = ar.status;
            continue;
        }
        triedMatch = true;
        ++matches;
    }

    if (token.isCanceled()) {
        res.outcome = PressOutcome::Canceled;
    } else if (triedMatch) {
        res.outcome = PressOutcome::Mismatch;
    } else if (badImage) {
        res.outcome = PressOutcome::BadImage;
    } else {
        res.outcome = PressOutcome::NoFinger;
    }
    return res;
}

bool OperationRunner::reinitSilentSensor(int64_t silenceMs, CancellationToken& token) {
    LOG(WARNING) << "no down irq for " << silenceMs << " ms, re-initializing sensor";
    if (mSensor->initSensor()) {
        return true;
    }
    token.sleepFor(kReinitRetryDelay);
    if (token.isCanceled()) {
        return false;
    }
    if (mSensor->initSensor()) {
        return true;
    }
    // The next operation's initSensorIfStale() retries from scratch.
    LOG(ERROR) << "sensor re-init failed twice";
    mSensor->markNeedsInit();
    return false;
}

bool OperationRunner::isFingerOnSensor(ListenState* listen, const CancellationToken& token) {
    mAlgo->resetAgcState();
    const CaptureResult cap = mSensor->captureWithFastAgc(
            listen->frame.data(), token.flag(), makeAgcEvaluator(), /*tryDirectFull=*/true);
    mAlgo->resetAgcState();
    if (cap.status != CaptureStatus::Ok) {
        return false;
    }
    int32_t cov = -1;
    int32_t q = -1;
    const AlgoFrameStatus st = mAlgo->probeFingerCoverage(listen->frame.data(), &cov, &q);
    LOG(INFO) << "probe cov=" << cov << " q=" << q << " status=" << static_cast<int>(st);
    // Only cache gain from a well-covered, sharp frame so partial/blurry taps do not drift it.
    if (cov >= kCoverageTh && q >= kQualityTh) {
        mSensor->setLastGoodGain(cap.gain);
    }
    return st != AlgoFrameStatus::NoFinger && st != AlgoFrameStatus::Error;
}

void OperationRunner::waitForLift(ListenState* listen, const CancellationToken& token,
                                  bool untilGone) {
    uint32_t pollMs = SileadSensor::kFingerUpPollMs;
    for (;;) {
        if (LockoutTracker::bootTimeMs() - listen->contactSinceMs >= kRestAwakeMs) {
            listen->awake.release();
        }
        const IrqWaitResult up = mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag(), pollMs);
        // The INT line can stay high without a finger, so ask the plate before waiting on.
        if (up != IrqWaitResult::Timeout || !untilGone || !isFingerOnSensor(listen, token)) {
            break;
        }
        pollMs = kRestPollMs;
    }
    listen->awake.hold();
}

bool OperationRunner::skipScreenOffPress(ListenState* listen, const CancellationToken& token) {
    if (!mPowerKeys) {
        return false;
    }
    const int64_t now = LockoutTracker::bootTimeMs();
    const int64_t restWindowMs = mLockPressResting ? std::numeric_limits<int64_t>::max()
                                                   : kScreenOffPressRestWindowMs;
    const bool pressing = mPowerKeys->isScreenOffPressActive(now);
    const bool resting =
            listen->presentAtArm && mPowerKeys->hadScreenOffPressWithin(now, restWindowMs);
    if (!pressing && !resting) {
        mLockPressResting = false;
        return false;
    }

    LOG(INFO) << "ignoring touch from screen-off power press (resting=" << resting << ")";
    waitForLift(listen, token, /*untilGone=*/true);
    // Canceled before the lift: the next operation still meets the same press.
    mLockPressResting = token.isCanceled();
    return true;
}

void OperationRunner::backoffAfterPhantom(ListenState* listen, const CancellationToken& token,
                                          std::chrono::milliseconds extraDelay) {
    // Keeps a chattering IRQ line from spinning captures back to back.
    if (listen->lastIrqMs - listen->lastPhantomMs > kPhantomBurstGapMs) {
        listen->phantoms = 0;
    }
    if (++listen->phantoms >= 2) {
        const int32_t steps = std::min(listen->phantoms, kPhantomBackoffSteps);
        if (steps == kPhantomBackoffSteps) {
            // A line that never settles must not keep the AP out of suspend.
            listen->awake.release();
        }
        token.sleepFor(std::chrono::milliseconds(steps * 200) + extraDelay);
        listen->awake.hold();
    }
    listen->lastPhantomMs = LockoutTracker::bootTimeMs();
    if (listen->phantoms % kPhantomReinitCount == 0) {
        LOG(WARNING) << listen->phantoms << " phantom irqs in a row, re-initializing sensor";
        mSensor->markNeedsInit();
        listen->lastReinitMs = listen->lastPhantomMs;
    }
}

bool OperationRunner::prepareListening(ListenState* listen) {
    // Boot-time setup alone can leave the sensor silent; re-init before waiting for IRQs.
    if (!mSensor->initSensorIfStale(kSensorReinitIntervalMs)) {
        LOG(ERROR) << "Failed to reset sensor before listening";
        mSensor->markNeedsInit();
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return false;
    }
    listen->frame = mAlgo->allocImageBuffer();
    if (!listen->frame) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return false;
    }
    return true;
}

bool OperationRunner::waitForTouch(ListenState* listen, CancellationToken& token) {
    while (!token.isCanceled()) {
        const IrqWaitResult w = mSensor->waitForFingerDown(
                0, token.flag(), &listen->awake, &listen->presentAtArm, listen->idleSilenceMs,
                [this] { return onIdle(); });
        if (w == IrqWaitResult::Canceled || token.isCanceled()) {
            break;
        }
        if (w == IrqWaitResult::Timeout) {
            if (!reinitSilentSensor(listen->idleSilenceMs, token)) {
                if (token.isCanceled()) {
                    break;
                }
                mCb->onError(Error::HW_UNAVAILABLE, 0);
                return false;
            }
            listen->lastReinitMs = LockoutTracker::bootTimeMs();
            listen->idleSilenceMs = std::min(listen->idleSilenceMs * 3, kIdleSilenceReinitMaxMs);
            continue;
        }
        if (w != IrqWaitResult::Irq) {
            mSensor->markNeedsInit();
            mCb->onError(Error::HW_UNAVAILABLE, 0);
            return false;
        }
        listen->lastIrqMs = LockoutTracker::bootTimeMs();
        if (!listen->presentAtArm || listen->contactSinceMs == 0) {
            listen->contactSinceMs = listen->lastIrqMs;
        }
        if (!skipScreenOffPress(listen, token)) {
            return true;
        }
    }
    mCb->onError(Error::CANCELED, 0);
    return false;
}

std::optional<PostUnlockWork> OperationRunner::authenticate(int64_t operationId,
                                                            CancellationToken& token) {
    if (token.isCanceled()) {
        mCb->onError(Error::CANCELED, 0);
        return std::nullopt;
    }
    if (checkLockoutBeforeAuth()) {
        return std::nullopt;
    }
    if (!mAlgo->isReady()) {
        // The framework opens a new session on this error, which initializes the algo again.
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return std::nullopt;
    }
    if (mAlgo->templateCount() <= 0) {
        LOG(WARNING) << "authenticate called with 0 enrolled templates";
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return std::nullopt;
    }

    ListenState listen(mSensor);
    if (!prepareListening(&listen)) {
        return std::nullopt;
    }

    while (waitForTouch(&listen, token)) {
        const int64_t t0 = LockoutTracker::bootTimeMs();
        const PressResult press = evaluateAuthPress(listen.frame.data(), token);
        const int64_t pressMs = LockoutTracker::bootTimeMs() - t0;
        if (press.outcome == PressOutcome::Matched) {
            const auto hat = buildAuthToken(operationId);
            mCb->onAcquired(AcquiredInfo::START, 0);
            mCb->onAcquired(AcquiredInfo::GOOD, 0);
            mCb->onAuthenticationSucceeded(press.matchedFid, hat);
        }
        LOG(INFO) << "press outcome=" << static_cast<int>(press.outcome)
                  << " fid=" << press.matchedFid << " cov=" << press.coverage
                  << " q=" << press.quality << " captures=" << press.captures
                  << " agc=" << press.usedAgc << " v0c=0x" << std::hex << press.gain.v0c
                  << std::dec << " present=" << listen.presentAtArm << " ms=" << pressMs;
        if (press.outcome == PressOutcome::Matched) {
            mMetaDirty = mLockout.clear() || mMetaDirty;
            mSensor->setLastGoodGain(press.gain);
            return PostUnlockWork{press.matchedFid};
        }
        if (press.outcome == PressOutcome::Canceled) {
            mCb->onError(Error::CANCELED, 0);
            return std::nullopt;
        }
        const bool postReinitPhantom =
                listen.lastReinitMs > 0 &&
                (t0 - listen.lastReinitMs) < kPostReinitPhantomWindowMs;
        if (press.outcome == PressOutcome::NoFinger ||
            (postReinitPhantom && press.outcome == PressOutcome::BadImage)) {
            backoffAfterPhantom(&listen, token);
            continue;
        }
        listen.touched();
        mCb->onAcquired(AcquiredInfo::START, 0);

        if (press.outcome == PressOutcome::Mismatch) {
            mCb->onAcquired(AcquiredInfo::GOOD, 0);
            mCb->onAuthenticationFailed();
            const LockoutStatus ls = mLockout.recordFailure();
            persistMeta();
            if (ls.mode == LockoutMode::Permanent) {
                mCb->onLockoutPermanent();
                return std::nullopt;
            }
            if (ls.mode == LockoutMode::Timed) {
                mCb->onLockoutTimed(ls.remainingMs);
                return std::nullopt;
            }
        } else {
            mCb->onAcquired(mapAlgoErrorToAcquired(press.lastQuality), 0);
        }

        if (!press.fingerGone) {
            // One touch is one attempt; a finger that never got a usable image may try again.
            waitForLift(&listen, token, press.outcome == PressOutcome::Mismatch);
        }
    }
    return std::nullopt;
}

std::optional<PostUnlockWork> OperationRunner::detectInteraction(CancellationToken& token) {
    if (token.isCanceled()) {
        mCb->onError(Error::CANCELED, 0);
        return std::nullopt;
    }
    ListenState listen(mSensor);
    if (!prepareListening(&listen)) {
        return std::nullopt;
    }

    // Verify each detect IRQ with a capture so a stuck-high IRQ line cannot wake-loop the screen.
    while (waitForTouch(&listen, token)) {
        const bool finger = isFingerOnSensor(&listen, token);
        if (token.isCanceled()) {
            continue;
        }
        if (finger) {
            mCb->onAcquired(AcquiredInfo::START, 0);
            mCb->onAcquired(AcquiredInfo::GOOD, 0);
            mCb->onInteractionDetected();
            return PostUnlockWork{};
        }

        LOG(WARNING) << "detect irq without finger, rearming";
        mSensor->waitForFingerUp(kFingerUpWaitMs, token.flag());
        backoffAfterPhantom(&listen, token, kDetectRearmDelay);
    }
    return std::nullopt;
}

void OperationRunner::finishPostUnlock(const PostUnlockWork& work, WorkerQueue& worker) {
    if (work.matchedFid > 0 && !worker.isStopping()) {
        auto wakelock = mSensor->acquireWakelock();
        // The algo learns from the frame it matched last, so only the write can wait.
        StoredTemplate updated{work.matchedFid, {}};
        if (mAlgo->maybeUpdateTemplate(updated.fid, SileadAlgo::kTplStoreThreshold,
                                       &updated.data)) {
            if (mPendingTemplate && mPendingTemplate->fid != updated.fid) {
                flushPending();
            }
            mPendingTemplate = std::move(updated);
        }
    }

    worker.runInterruptibleTail([this](const CancellationToken& tail) {
        mSensor->waitForFingerUp(kFingerUpWaitMs, tail.flag());
    });
}

void OperationRunner::enumerateEnrollments() {
    mCb->onEnrollmentsEnumerated(mEnrolledFids);
}

void OperationRunner::removeEnrollments(const std::vector<int32_t>& enrollmentIds) {
    std::vector<int32_t> removed;
    removed.reserve(enrollmentIds.size());
    for (int32_t fid : enrollmentIds) {
        if (!mStore.removeTemplate(fid)) {
            continue;
        }
        mAlgo->removeTemplate(fid);
        if (mPendingTemplate && mPendingTemplate->fid == fid) {
            mPendingTemplate.reset();
        }
        removed.push_back(fid);
        mEnrolledFids.erase(std::remove(mEnrolledFids.begin(), mEnrolledFids.end(), fid),
                            mEnrolledFids.end());
    }
    if (mEnrolledFids.empty() && mAuthenticatorId != 0) {
        mAuthenticatorId = 0;
        persistMeta();
    }
    mCb->onEnrollmentsRemoved(removed);
}

void OperationRunner::getAuthenticatorId() {
    const int64_t id = mEnrolledFids.empty() ? 0 : static_cast<int64_t>(mAuthenticatorId);
    mCb->onAuthenticatorIdRetrieved(id);
}

void OperationRunner::invalidateAuthenticatorId() {
    int64_t newId = 0;
    if (!mEnrolledFids.empty()) {
        mAuthenticatorId = static_cast<uint64_t>(randomNonZero64());
        persistMeta();
        newId = static_cast<int64_t>(mAuthenticatorId);
    }
    mCb->onAuthenticatorIdInvalidated(newId);
}

void OperationRunner::resetLockout(const keymaster::HardwareAuthToken& hat) {
    if (hat.mac.empty()) {
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        return;
    }
    if (hat.userId != 0) {
        mSecureUserId = hat.userId;
    }
    mLockout.clear();
    persistMeta();
    mCb->onLockoutCleared();
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
