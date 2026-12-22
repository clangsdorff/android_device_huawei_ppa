/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#include "session/WorkerQueue.h"

namespace aidl::android::hardware::biometrics::fingerprint::ppa {

WorkerQueue::WorkerQueue(CancelHook onCancelWait, IdleHook onIdle)
    : mOnCancelWait(std::move(onCancelWait)),
      mOnIdle(std::move(onIdle)),
      mThread(&WorkerQueue::workerLoop, this) {}

WorkerQueue::~WorkerQueue() {
    stopAndJoin();
}

void WorkerQueue::invokeCancelHook() {
    if (mOnCancelWait) {
        mOnCancelWait();
    }
}

void WorkerQueue::enqueue(std::function<void()> task) {
    bool interruptTail = false;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping.load(std::memory_order_acquire)) {
            return;
        }
        mQueue.push_back(QueueItem{nullptr, std::move(task)});
        if (mIdleTailToken) {
            mIdleTailToken->cancel();
            interruptTail = true;
        }
    }
    if (interruptTail) {
        invokeCancelHook();
    }
    mCv.notify_one();
}

void WorkerQueue::enqueueCancelable(
        std::shared_ptr<CancellationToken> token,
        std::function<void(const std::shared_ptr<CancellationToken>&)> task) {
    bool interruptTail = false;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping.load(std::memory_order_acquire)) {
            return;
        }
        auto bound = [fn = std::move(task), token]() { fn(token); };
        mQueue.push_back(QueueItem{std::move(token), std::move(bound)});
        if (mIdleTailToken) {
            mIdleTailToken->cancel();
            interruptTail = true;
        }
    }
    if (interruptTail) {
        invokeCancelHook();
    }
    mCv.notify_one();
}

void WorkerQueue::cancelToken(const std::shared_ptr<CancellationToken>& token) {
    if (!token) {
        return;
    }
    token->cancel();

    bool isActive = false;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        isActive = (mActiveToken == token);
    }
    if (isActive) {
        invokeCancelHook();
    }
}

void WorkerQueue::runInterruptibleTail(
        const std::function<void(const CancellationToken&)>& tailFn) {
    std::shared_ptr<CancellationToken> tailToken;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping.load(std::memory_order_acquire) || !mQueue.empty()) {
            return;
        }
        tailToken = std::make_shared<CancellationToken>();
        mIdleTailToken = tailToken;
    }

    tailFn(*tailToken);

    std::lock_guard<std::mutex> lock(mMutex);
    if (mIdleTailToken == tailToken) {
        mIdleTailToken.reset();
    }
}

void WorkerQueue::requestClose(std::function<void()> onClosed) {
    bool wakeHardware = false;
    {
        std::lock_guard<std::mutex> lock(mMutex);
        if (mStopping.exchange(true, std::memory_order_acq_rel)) {
            return;
        }
        mQueue.clear();
        if (mActiveToken) {
            mActiveToken->cancel();
            wakeHardware = true;
        }
        if (mIdleTailToken) {
            mIdleTailToken->cancel();
            wakeHardware = true;
        }
        mOnClosed = std::move(onClosed);
    }
    if (wakeHardware) {
        invokeCancelHook();
    }
    mCv.notify_all();
}

void WorkerQueue::stopAndJoin() {
    requestClose({});
    if (mThread.joinable() && mThread.get_id() != std::this_thread::get_id()) {
        mThread.join();
    }
}

void WorkerQueue::waitForWork(std::unique_lock<std::mutex>& lock) {
    const auto hasWork = [this] {
        return mStopping.load(std::memory_order_acquire) || !mQueue.empty();
    };
    while (!hasWork()) {
        std::optional<std::chrono::milliseconds> delay;
        if (mOnIdle) {
            lock.unlock();
            delay = mOnIdle();
            lock.lock();
        }
        if (delay) {
            mCv.wait_for(lock, *delay, hasWork);
        } else {
            mCv.wait(lock, hasWork);
        }
    }
}

void WorkerQueue::workerLoop() {
    std::function<void()> onClosed;
    for (;;) {
        QueueItem item;
        {
            std::unique_lock<std::mutex> lock(mMutex);
            waitForWork(lock);
            if (mStopping.load(std::memory_order_acquire)) {
                onClosed = std::move(mOnClosed);
                mActiveToken.reset();
                mIdleTailToken.reset();
                break;
            }
            item = std::move(mQueue.front());
            mQueue.pop_front();
            mActiveToken = item.token;
        }

        if (item.fn) {
            item.fn();
        }

        {
            std::lock_guard<std::mutex> lock(mMutex);
            mActiveToken.reset();
        }
    }

    if (onClosed) {
        onClosed();
    }
}

}  // namespace aidl::android::hardware::biometrics::fingerprint::ppa
