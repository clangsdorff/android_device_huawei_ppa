/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

class CancellationToken {
  public:
    void cancel() {
        {
            std::lock_guard<std::mutex> lock(mMutex);
            mCanceled.store(true, std::memory_order_release);
        }
        mCv.notify_all();
    }

    bool isCanceled() const { return mCanceled.load(std::memory_order_acquire); }

    const std::atomic<bool>& flag() const { return mCanceled; }

    bool sleepFor(std::chrono::milliseconds duration) const {
        std::unique_lock<std::mutex> lock(mMutex);
        return !mCv.wait_for(lock, duration,
                             [this] { return mCanceled.load(std::memory_order_acquire); });
    }

  private:
    std::atomic<bool> mCanceled{false};
    mutable std::mutex mMutex;
    mutable std::condition_variable mCv;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
