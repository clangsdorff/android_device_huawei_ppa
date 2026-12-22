/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "session/CancellationToken.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

class WorkerQueue {
  public:
    using CancelHook = std::function<void()>;
    // Runs on the worker thread whenever the queue is empty. Returns the delay until it wants
    // to run again, or nothing to sleep until the next task.
    using IdleHook = std::function<std::optional<std::chrono::milliseconds>()>;

    explicit WorkerQueue(CancelHook onCancelWait, IdleHook onIdle = {});
    ~WorkerQueue();

    WorkerQueue(const WorkerQueue&) = delete;
    WorkerQueue& operator=(const WorkerQueue&) = delete;

    void enqueue(std::function<void()> task);
    void enqueueCancelable(
            std::shared_ptr<CancellationToken> token,
            std::function<void(const std::shared_ptr<CancellationToken>&)> task);

    void cancelToken(const std::shared_ptr<CancellationToken>& token);

    // Must be called from the worker thread; cancelled immediately if a new task or close arrives.
    void runInterruptibleTail(const std::function<void(const CancellationToken&)>& tailFn);

    bool isStopping() const { return mStopping.load(std::memory_order_acquire); }

    void requestClose(std::function<void()> onClosed);
    void stopAndJoin();

  private:
    struct QueueItem {
        std::shared_ptr<CancellationToken> token;
        std::function<void()> fn;
    };

    void workerLoop();
    void waitForWork(std::unique_lock<std::mutex>& lock);
    void invokeCancelHook();

    CancelHook mOnCancelWait;
    IdleHook mOnIdle;
    std::atomic<bool> mStopping{false};

    std::mutex mMutex;
    std::condition_variable mCv;
    std::deque<QueueItem> mQueue;
    std::shared_ptr<CancellationToken> mActiveToken;
    std::shared_ptr<CancellationToken> mIdleTailToken;
    std::function<void()> mOnClosed;

    std::thread mThread;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
