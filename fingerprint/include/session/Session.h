/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "algo/SileadAlgo.h"
#include "hw/SileadSensor.h"
#include "session/CancellationToken.h"
#include "session/OperationRunner.h"
#include "session/WorkerQueue.h"

#include <aidl/android/hardware/biometrics/common/BnCancellationSignal.h>
#include <aidl/android/hardware/biometrics/fingerprint/BnSession.h>
#include <aidl/android/hardware/biometrics/fingerprint/ISessionCallback.h>
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <vector>

namespace aidl::android::hardware::biometrics::fingerprint {

namespace common = aidl::android::hardware::biometrics::common;
namespace keymaster = aidl::android::hardware::keymaster;

class Session : public BnSession {
  public:
    Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb,
            ppa::SileadSensor* sensor, ppa::SileadAlgo* algo,
            const ppa::PowerKeyMonitor* powerKeys);
    ~Session() override;

    void linkToDeath(AIBinder* binder);
    bool isClosed() const { return mClosed.load(std::memory_order_acquire); }
    void closeAndWait();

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
    class CancellationSignalImpl : public common::BnCancellationSignal {
      public:
        CancellationSignalImpl(std::weak_ptr<Session> session,
                               std::shared_ptr<ppa::CancellationToken> token)
            : mSession(std::move(session)), mToken(std::move(token)) {}

        ndk::ScopedAStatus cancel() override;

      private:
        std::weak_ptr<Session> mSession;
        std::shared_ptr<ppa::CancellationToken> mToken;
    };

    struct DeathCookie {
        std::weak_ptr<Session> session;
    };

    static void onClientDeath(void* cookie);
    static void onDeathUnlinked(void* cookie);

    void cancelOperation(const std::shared_ptr<ppa::CancellationToken>& token);
    void unlinkDeathRecipient();

    std::shared_ptr<ISessionCallback> mCb;
    std::atomic<bool> mClosed{false};

    std::mutex mDeathMutex;
    AIBinder_DeathRecipient* mDeathRecipient = nullptr;
    AIBinder* mLinkedBinder = nullptr;
    DeathCookie* mDeathCookie = nullptr;

    ppa::OperationRunner mRunner;
    // Declared last so the worker thread joins before mRunner and mCb are destroyed.
    ppa::WorkerQueue mWorker;
};

}  // namespace aidl::android::hardware::biometrics::fingerprint
