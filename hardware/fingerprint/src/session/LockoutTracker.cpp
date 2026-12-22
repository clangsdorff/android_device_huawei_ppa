/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#include "session/LockoutTracker.h"

#include <algorithm>
#include <time.h>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

int64_t LockoutTracker::bootTimeMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL +
           static_cast<int64_t>(ts.tv_nsec / 1000000LL);
}

LockoutTracker::LockoutTracker(ClockFn clockFn)
    : mClock(clockFn ? std::move(clockFn) : ClockFn(&LockoutTracker::bootTimeMs)) {}

void LockoutTracker::load(int32_t failedAttempts, bool permanentLockout,
                          int64_t lockoutUntilMs) {
    mFailedAttempts = std::max(0, failedAttempts);
    mPermanent = permanentLockout || (mFailedAttempts >= kPermanentThreshold);
    mLockoutUntilMs = mPermanent ? 0 : lockoutUntilMs;
}

LockoutStatus LockoutTracker::check() {
    if (mPermanent) {
        return {LockoutMode::Permanent, 0, false};
    }
    if (mLockoutUntilMs > 0) {
        const int64_t now = mClock();
        const int64_t rem = mLockoutUntilMs - now;
        // More than a full period left means the deadline was stored before a reboot.
        if (rem > 0 && rem <= kTimedDurationMs) {
            return {LockoutMode::Timed, rem, false};
        }
        // Timed lockout expired; keep failedAttempts counting toward permanent lockout.
        mLockoutUntilMs = 0;
        return {LockoutMode::None, 0, true};
    }
    return {LockoutMode::None, 0, false};
}

LockoutStatus LockoutTracker::recordFailure() {
    if (mPermanent) {
        return {LockoutMode::Permanent, 0, false};
    }
    ++mFailedAttempts;
    if (mFailedAttempts >= kPermanentThreshold) {
        mPermanent = true;
        mLockoutUntilMs = 0;
        return {LockoutMode::Permanent, 0, false};
    }
    if ((mFailedAttempts % kTimedThreshold) == 0) {
        mLockoutUntilMs = mClock() + kTimedDurationMs;
        return {LockoutMode::Timed, kTimedDurationMs, false};
    }
    return {LockoutMode::None, 0, false};
}

bool LockoutTracker::clear() {
    const bool changed = (mFailedAttempts != 0 || mLockoutUntilMs != 0 || mPermanent);
    mFailedAttempts = 0;
    mLockoutUntilMs = 0;
    mPermanent = false;
    return changed;
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
