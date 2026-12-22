/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "FingerprintSession"

#include "session/Session.h"

#include <android-base/logging.h>

namespace aidl::android::hardware::biometrics::fingerprint {

ndk::ScopedAStatus Session::CancellationSignalImpl::cancel() {
    mToken->cancel();
    if (auto session = mSession.lock()) {
        session->cancelOperation(mToken);
    }
    return ndk::ScopedAStatus::ok();
}

void Session::onClientDeath(void* cookie) {
    auto* dc = static_cast<DeathCookie*>(cookie);
    if (!dc) {
        return;
    }
    if (auto session = dc->session.lock()) {
        LOG(INFO) << "Client died, closing session";
        session->close();
    }
}

void Session::onDeathUnlinked(void* cookie) {
    delete static_cast<DeathCookie*>(cookie);
}

Session::Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb,
                 ppa::SileadSensor* sensor, ppa::SileadAlgo* algo,
                 const ppa::PowerKeyMonitor* powerKeys)
    : mCb(std::move(cb)),
      mRunner(userId, mCb, sensor, algo, powerKeys),
      mWorker(
              [sensor]() {
                  if (sensor) {
                      sensor->cancelPendingWait();
                  }
              },
              [this] { return mRunner.onIdle(); }) {
    LOG(INFO) << "Session opened (sensorId=" << sensorId << ", userId=" << userId << ")";
    mWorker.enqueue([this] { mRunner.loadDatabase(); });
}

Session::~Session() {
    mWorker.stopAndJoin();
    unlinkDeathRecipient();

    std::lock_guard<std::mutex> lock(mDeathMutex);
    if (mDeathRecipient) {
        AIBinder_DeathRecipient_delete(mDeathRecipient);
        mDeathRecipient = nullptr;
    }
}

void Session::linkToDeath(AIBinder* binder) {
    if (!binder) {
        return;
    }
    std::lock_guard<std::mutex> lock(mDeathMutex);
    if (mClosed.load(std::memory_order_acquire)) {
        return;
    }
    if (!mDeathRecipient) {
        mDeathRecipient = AIBinder_DeathRecipient_new(onClientDeath);
        AIBinder_DeathRecipient_setOnUnlinked(mDeathRecipient, onDeathUnlinked);
    }
    auto* cookie = new DeathCookie{ref<Session>()};
    const binder_status_t st = AIBinder_linkToDeath(binder, mDeathRecipient, cookie);
    if (st != STATUS_OK) {
        // libbinder already released the cookie through onDeathUnlinked().
        LOG(WARNING) << "AIBinder_linkToDeath failed: " << st;
        return;
    }
    mLinkedBinder = binder;
    mDeathCookie = cookie;
}

void Session::unlinkDeathRecipient() {
    AIBinder_DeathRecipient* recipient = nullptr;
    AIBinder* binder = nullptr;
    DeathCookie* cookie = nullptr;
    {
        std::lock_guard<std::mutex> lock(mDeathMutex);
        recipient = mDeathRecipient;
        binder = mLinkedBinder;
        cookie = mDeathCookie;
        mLinkedBinder = nullptr;
        mDeathCookie = nullptr;
    }
    if (recipient && binder && cookie) {
        AIBinder_unlinkToDeath(binder, recipient, cookie);
    }
}

void Session::cancelOperation(const std::shared_ptr<ppa::CancellationToken>& token) {
    mWorker.cancelToken(token);
}

void Session::closeAndWait() {
    close();
    mWorker.stopAndJoin();
}

ndk::ScopedAStatus Session::generateChallenge() {
    mWorker.enqueue([this] { mRunner.generateChallenge(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::revokeChallenge(int64_t challenge) {
    mWorker.enqueue([this, challenge] { mRunner.revokeChallenge(challenge); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enroll(const keymaster::HardwareAuthToken& hat,
                                   std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<ppa::CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    mWorker.enqueueCancelable(token, [this, hat](const std::shared_ptr<ppa::CancellationToken>& t) {
        if (auto post = mRunner.enroll(hat, *t)) {
            mRunner.finishPostUnlock(*post, mWorker);
        }
    });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::authenticate(int64_t operationId,
                                         std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<ppa::CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    mWorker.enqueueCancelable(
            token, [this, operationId](const std::shared_ptr<ppa::CancellationToken>& t) {
                if (auto post = mRunner.authenticate(operationId, *t)) {
                    mRunner.finishPostUnlock(*post, mWorker);
                }
            });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::detectInteraction(std::shared_ptr<common::ICancellationSignal>* out) {
    if (!out) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    auto token = std::make_shared<ppa::CancellationToken>();
    *out = ndk::SharedRefBase::make<CancellationSignalImpl>(ref<Session>(), token);
    mWorker.enqueueCancelable(token, [this](const std::shared_ptr<ppa::CancellationToken>& t) {
        if (auto post = mRunner.detectInteraction(*t)) {
            mRunner.finishPostUnlock(*post, mWorker);
        }
    });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enumerateEnrollments() {
    mWorker.enqueue([this] { mRunner.enumerateEnrollments(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::removeEnrollments(const std::vector<int32_t>& enrollmentIds) {
    mWorker.enqueue([this, enrollmentIds] { mRunner.removeEnrollments(enrollmentIds); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::getAuthenticatorId() {
    mWorker.enqueue([this] { mRunner.getAuthenticatorId(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::invalidateAuthenticatorId() {
    mWorker.enqueue([this] { mRunner.invalidateAuthenticatorId(); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::resetLockout(const keymaster::HardwareAuthToken& hat) {
    mWorker.enqueue([this, hat] { mRunner.resetLockout(hat); });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::close() {
    if (mClosed.exchange(true, std::memory_order_acq_rel)) {
        return ndk::ScopedAStatus::ok();
    }
    unlinkDeathRecipient();
    mWorker.requestClose([this] {
        mCb->onSessionClosed();
        mRunner.flushPending();
    });
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerDown(int32_t, int32_t, int32_t, float, float) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerUp(int32_t) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onUiReady() {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::authenticateWithContext(
        int64_t operationId, const common::OperationContext&,
        std::shared_ptr<common::ICancellationSignal>* out) {
    return authenticate(operationId, out);
}

ndk::ScopedAStatus Session::enrollWithContext(const keymaster::HardwareAuthToken& hat,
                                              const common::OperationContext&,
                                              std::shared_ptr<common::ICancellationSignal>* out) {
    return enroll(hat, out);
}

ndk::ScopedAStatus Session::detectInteractionWithContext(
        const common::OperationContext&, std::shared_ptr<common::ICancellationSignal>* out) {
    return detectInteraction(out);
}

ndk::ScopedAStatus Session::onPointerDownWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerUpWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onContextChanged(const common::OperationContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onPointerCancelWithContext(const PointerContext&) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::setIgnoreDisplayTouches(bool) {
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::biometrics::fingerprint
