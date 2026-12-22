/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <cstdint>
#include <functional>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

enum class LockoutMode {
    None,
    Timed,
    Permanent,
};

struct LockoutStatus {
    LockoutMode mode = LockoutMode::None;
    int64_t remainingMs = 0;
    bool expiredNow = false;
};

class LockoutTracker {
  public:
    static constexpr int32_t kTimedThreshold = 5;
    static constexpr int32_t kPermanentThreshold = 20;
    static constexpr int64_t kTimedDurationMs = 30000;

    using ClockFn = std::function<int64_t()>;

    explicit LockoutTracker(ClockFn clockFn = {});

    void load(int32_t failedAttempts, bool permanentLockout, int64_t lockoutUntilMs);
    LockoutStatus check();
    LockoutStatus recordFailure();
    bool clear();

    int32_t failedAttempts() const { return mFailedAttempts; }
    bool isPermanent() const { return mPermanent; }
    // End of the timed lockout on CLOCK_BOOTTIME, 0 without one.
    int64_t lockoutUntilMs() const { return mLockoutUntilMs; }

    static int64_t bootTimeMs();

  private:
    ClockFn mClock;
    int32_t mFailedAttempts = 0;
    int64_t mLockoutUntilMs = 0;
    bool mPermanent = false;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
