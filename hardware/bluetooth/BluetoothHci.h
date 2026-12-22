/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <aidl/android/hardware/bluetooth/BnBluetoothHci.h>
#include <aidl/android/hardware/bluetooth/IBluetoothHciCallbacks.h>
#include <android-base/unique_fd.h>

#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace aidl::android::hardware::bluetooth::ppa {

class BluetoothHci : public BnBluetoothHci {
  public:
    BluetoothHci();
    ~BluetoothHci() override;

    ndk::ScopedAStatus initialize(const std::shared_ptr<IBluetoothHciCallbacks>& callback) override;
    ndk::ScopedAStatus close() override;
    ndk::ScopedAStatus sendHciCommand(const std::vector<uint8_t>& packet) override;
    ndk::ScopedAStatus sendAclData(const std::vector<uint8_t>& packet) override;
    ndk::ScopedAStatus sendScoData(const std::vector<uint8_t>& packet) override;
    ndk::ScopedAStatus sendIsoData(const std::vector<uint8_t>& packet) override;

  private:
    enum class State { kClosed, kInitializing, kOpen };

    static void onClientDied(void* cookie);

    bool openDevice();
    void closeLocked();
    bool startReader();
    void stopReader();
    void readerLoop();
    void consume(std::vector<uint8_t>& buffer);
    void dispatch(uint8_t type, std::vector<uint8_t> packet);
    bool write(uint8_t type, const std::vector<uint8_t>& packet);
    std::optional<uint8_t> sendVendorCommand(uint16_t opcode, const std::vector<uint8_t>& params);
    bool configureController();
    ndk::ScopedAStatus send(uint8_t type, const std::vector<uint8_t>& packet);

    std::mutex mLifecycleMutex;
    State mState = State::kClosed;

    ::android::base::unique_fd mFd;
    ::android::base::unique_fd mStopFd;
    std::thread mReader;
    std::mutex mWriteMutex;

    std::mutex mCallbackMutex;
    std::condition_variable mCommandCv;
    std::shared_ptr<IBluetoothHciCallbacks> mCallbacks;
    bool mForward = false;
    std::optional<uint16_t> mPendingOpcode;
    std::optional<uint8_t> mPendingStatus;

    ndk::ScopedAIBinder_DeathRecipient mDeathRecipient;
};

}  // namespace aidl::android::hardware::bluetooth::ppa
