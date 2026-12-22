/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.bluetooth-service.ppa"

#include "BluetoothHci.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/stringprintf.h>
#include <android-base/strings.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <poll.h>
#include <string>
#include <sys/eventfd.h>
#include <unistd.h>

namespace aidl::android::hardware::bluetooth::ppa {

namespace {

using ::android::base::StringPrintf;

constexpr char kDevicePath[] = "/dev/hwbt";
// Written by the hi1102a connectivity daemon from the factory nv.
constexpr char kBdAddrPath[] = "/data/vendor/bluedroid/macbt";

constexpr uint8_t kTypeCommand = 0x01;
constexpr uint8_t kTypeAcl = 0x02;
constexpr uint8_t kTypeSco = 0x03;
constexpr uint8_t kTypeEvent = 0x04;
constexpr uint8_t kTypeIso = 0x05;

constexpr uint8_t kEventCommandComplete = 0x0e;
constexpr uint8_t kEventCommandStatus = 0x0f;

constexpr uint16_t kOpcodeFeatureConfig = 0xfc0b;
constexpr uint16_t kOpcodeWriteBdAddr = 0xfc32;

// BT_TX_MAX_FRAME in the bfgx driver, packet type byte included.
constexpr size_t kMaxTxFrame = 1500;

constexpr int kOpenAttempts = 3;
constexpr auto kOpenRetryDelay = std::chrono::seconds(1);
constexpr auto kCommandTimeout = std::chrono::seconds(2);
constexpr int kWriteAttempts = 200;
constexpr auto kWriteRetryDelay = std::chrono::milliseconds(5);

std::optional<std::array<uint8_t, 6>> readBdAddr() {
    std::string text;
    if (!::android::base::ReadFileToString(kBdAddrPath, &text)) {
        PLOG(WARNING) << "Unable to read " << kBdAddrPath;
        return std::nullopt;
    }
    text = ::android::base::Trim(text);

    std::array<uint8_t, 6> addr{};
    if (text.size() != 17 ||
        sscanf(text.c_str(), "%2hhx:%2hhx:%2hhx:%2hhx:%2hhx:%2hhx", &addr[0], &addr[1], &addr[2],
               &addr[3], &addr[4], &addr[5]) != 6) {
        LOG(WARNING) << "Malformed address in " << kBdAddrPath;
        return std::nullopt;
    }
    if (std::all_of(addr.begin(), addr.end(), [](uint8_t b) { return b == 0; })) {
        LOG(WARNING) << "Empty address in " << kBdAddrPath;
        return std::nullopt;
    }
    return addr;
}

void reportInit(const std::shared_ptr<IBluetoothHciCallbacks>& callback, Status result) {
    const ndk::ScopedAStatus status = callback->initializationComplete(result);
    if (!status.isOk()) {
        LOG(ERROR) << "initializationComplete failed: " << status.getDescription();
    }
}

}  // namespace

BluetoothHci::BluetoothHci()
    : mDeathRecipient(AIBinder_DeathRecipient_new(&BluetoothHci::onClientDied)) {}

BluetoothHci::~BluetoothHci() {
    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    closeLocked();
}

void BluetoothHci::onClientDied(void* cookie) {
    LOG(WARNING) << "Bluetooth stack died, closing the controller";
    static_cast<BluetoothHci*>(cookie)->close();
}

ndk::ScopedAStatus BluetoothHci::initialize(
        const std::shared_ptr<IBluetoothHciCallbacks>& callback) {
    if (callback == nullptr) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }

    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    if (mState != State::kClosed) {
        LOG(ERROR) << "initialize: already initialized";
        reportInit(callback, Status::ALREADY_INITIALIZED);
        return ndk::ScopedAStatus::ok();
    }
    mState = State::kInitializing;

    if (!openDevice()) {
        mState = State::kClosed;
        reportInit(callback, Status::UNABLE_TO_OPEN_INTERFACE);
        return ndk::ScopedAStatus::ok();
    }

    {
        std::lock_guard<std::mutex> cbLock(mCallbackMutex);
        mCallbacks = callback;
        mForward = false;
    }

    if (!startReader() || !configureController()) {
        closeLocked();
        reportInit(callback, Status::HARDWARE_INITIALIZATION_ERROR);
        return ndk::ScopedAStatus::ok();
    }

    const binder_status_t linked =
            AIBinder_linkToDeath(callback->asBinder().get(), mDeathRecipient.get(), this);
    if (linked != STATUS_OK) {
        LOG(ERROR) << "linkToDeath failed: " << linked;
        closeLocked();
        reportInit(callback, Status::HARDWARE_INITIALIZATION_ERROR);
        return ndk::ScopedAStatus::ok();
    }

    {
        std::lock_guard<std::mutex> cbLock(mCallbackMutex);
        mForward = true;
    }
    mState = State::kOpen;

    LOG(INFO) << "Controller initialized";
    reportInit(callback, Status::SUCCESS);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus BluetoothHci::close() {
    std::lock_guard<std::mutex> lock(mLifecycleMutex);
    if (mState != State::kClosed) {
        closeLocked();
        LOG(INFO) << "Controller closed";
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus BluetoothHci::sendHciCommand(const std::vector<uint8_t>& packet) {
    return send(kTypeCommand, packet);
}

ndk::ScopedAStatus BluetoothHci::sendAclData(const std::vector<uint8_t>& packet) {
    return send(kTypeAcl, packet);
}

ndk::ScopedAStatus BluetoothHci::sendScoData(const std::vector<uint8_t>& packet) {
    return send(kTypeSco, packet);
}

ndk::ScopedAStatus BluetoothHci::sendIsoData(const std::vector<uint8_t>& packet) {
    return send(kTypeIso, packet);
}

ndk::ScopedAStatus BluetoothHci::send(uint8_t type, const std::vector<uint8_t>& packet) {
    if (packet.empty()) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_ARGUMENT);
    }
    if (!write(type, packet)) {
        return ndk::ScopedAStatus::fromExceptionCode(EX_ILLEGAL_STATE);
    }
    return ndk::ScopedAStatus::ok();
}

bool BluetoothHci::openDevice() {
    for (int attempt = 1; attempt <= kOpenAttempts; ++attempt) {
        // Opening powers up the bfgx bt subsystem and loads its firmware.
        ::android::base::unique_fd fd(TEMP_FAILURE_RETRY(open(kDevicePath, O_RDWR | O_CLOEXEC)));
        if (fd.ok()) {
            std::lock_guard<std::mutex> lock(mWriteMutex);
            mFd = std::move(fd);
            return true;
        }
        PLOG(ERROR) << "Unable to open " << kDevicePath << ", attempt " << attempt;
        if (attempt < kOpenAttempts) {
            std::this_thread::sleep_for(kOpenRetryDelay);
        }
    }
    return false;
}

void BluetoothHci::closeLocked() {
    stopReader();
    {
        std::lock_guard<std::mutex> lock(mWriteMutex);
        mFd.reset();
    }

    std::shared_ptr<IBluetoothHciCallbacks> callbacks;
    {
        std::lock_guard<std::mutex> lock(mCallbackMutex);
        callbacks = std::move(mCallbacks);
        mCallbacks.reset();
        mForward = false;
        mPendingOpcode.reset();
        mPendingStatus.reset();
    }
    if (callbacks != nullptr && mState == State::kOpen) {
        AIBinder_unlinkToDeath(callbacks->asBinder().get(), mDeathRecipient.get(), this);
    }
    mState = State::kClosed;
}

bool BluetoothHci::startReader() {
    mStopFd.reset(eventfd(0, EFD_CLOEXEC));
    if (!mStopFd.ok()) {
        PLOG(ERROR) << "eventfd failed";
        return false;
    }
    mReader = std::thread(&BluetoothHci::readerLoop, this);
    return true;
}

void BluetoothHci::stopReader() {
    if (mReader.joinable()) {
        const uint64_t one = 1;
        if (TEMP_FAILURE_RETRY(::write(mStopFd.get(), &one, sizeof(one))) !=
            static_cast<ssize_t>(sizeof(one))) {
            PLOG(ERROR) << "Unable to signal the reader";
        }
        mReader.join();
    }
    mStopFd.reset();
}

void BluetoothHci::readerLoop() {
    std::vector<uint8_t> buffer;
    std::array<uint8_t, 2048> chunk;
    pollfd fds[2] = {
            {mFd.get(), POLLIN, 0},
            {mStopFd.get(), POLLIN, 0},
    };

    while (true) {
        if (TEMP_FAILURE_RETRY(poll(fds, 2, -1)) < 0) {
            PLOG(ERROR) << "poll failed";
            break;
        }
        if (fds[1].revents != 0) {
            break;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            LOG(ERROR) << kDevicePath << " poll error " << fds[0].revents;
            break;
        }
        if (!(fds[0].revents & POLLIN)) {
            continue;
        }

        // The driver hands out one received frame per read and returns 0 on an empty queue.
        const ssize_t n = TEMP_FAILURE_RETRY(read(mFd.get(), chunk.data(), chunk.size()));
        if (n < 0) {
            if (errno == EAGAIN) {
                continue;
            }
            PLOG(ERROR) << "read failed";
            break;
        }
        if (n == 0) {
            continue;
        }
        buffer.insert(buffer.end(), chunk.begin(), chunk.begin() + n);
        consume(buffer);
    }
}

void BluetoothHci::consume(std::vector<uint8_t>& buffer) {
    size_t offset = 0;
    while (offset < buffer.size()) {
        const uint8_t type = buffer[offset];
        size_t headerSize;
        switch (type) {
            case kTypeEvent:
                headerSize = 2;
                break;
            case kTypeSco:
                headerSize = 3;
                break;
            case kTypeAcl:
            case kTypeIso:
                headerSize = 4;
                break;
            default:
                LOG(ERROR) << "Dropping " << buffer.size() - offset
                           << " bytes after unknown packet type " << static_cast<int>(type);
                buffer.clear();
                return;
        }

        const size_t available = buffer.size() - offset - 1;
        if (available < headerSize) {
            break;
        }
        const uint8_t* header = buffer.data() + offset + 1;
        size_t payloadSize;
        switch (type) {
            case kTypeEvent:
                payloadSize = header[1];
                break;
            case kTypeSco:
                payloadSize = header[2];
                break;
            case kTypeAcl:
                payloadSize = header[2] | (header[3] << 8);
                break;
            default:
                payloadSize = (header[2] | (header[3] << 8)) & 0x3fff;
                break;
        }
        if (available < headerSize + payloadSize) {
            break;
        }

        dispatch(type, std::vector<uint8_t>(header, header + headerSize + payloadSize));
        offset += 1 + headerSize + payloadSize;
    }
    buffer.erase(buffer.begin(), buffer.begin() + offset);
}

void BluetoothHci::dispatch(uint8_t type, std::vector<uint8_t> packet) {
    std::shared_ptr<IBluetoothHciCallbacks> callbacks;
    {
        std::lock_guard<std::mutex> lock(mCallbackMutex);
        if (type == kTypeEvent && mPendingOpcode.has_value() && packet.size() >= 6) {
            std::optional<uint8_t> status;
            if (packet[0] == kEventCommandComplete &&
                (packet[3] | (packet[4] << 8)) == *mPendingOpcode) {
                status = packet[5];
            } else if (packet[0] == kEventCommandStatus &&
                       (packet[4] | (packet[5] << 8)) == *mPendingOpcode) {
                status = packet[2];
            }
            if (status.has_value()) {
                mPendingOpcode.reset();
                mPendingStatus = status;
                mCommandCv.notify_all();
                return;
            }
        }
        if (!mForward) {
            LOG(WARNING) << "Dropping packet type " << static_cast<int>(type)
                         << " received before initialization";
            return;
        }
        callbacks = mCallbacks;
    }
    if (callbacks == nullptr) {
        return;
    }

    ndk::ScopedAStatus status = ndk::ScopedAStatus::ok();
    switch (type) {
        case kTypeEvent:
            status = callbacks->hciEventReceived(packet);
            break;
        case kTypeAcl:
            status = callbacks->aclDataReceived(packet);
            break;
        case kTypeSco:
            status = callbacks->scoDataReceived(packet);
            break;
        case kTypeIso:
            status = callbacks->isoDataReceived(packet);
            break;
    }
    if (!status.isOk()) {
        LOG(ERROR) << "Callback for packet type " << static_cast<int>(type)
                   << " failed: " << status.getDescription();
    }
}

bool BluetoothHci::write(uint8_t type, const std::vector<uint8_t>& packet) {
    if (packet.size() + 1 > kMaxTxFrame) {
        LOG(ERROR) << "Dropping " << packet.size() << " byte packet, over the driver limit";
        return false;
    }

    // One write per frame: the driver treats a lone 1 byte write as the type of the next one.
    std::vector<uint8_t> frame;
    frame.reserve(packet.size() + 1);
    frame.push_back(type);
    frame.insert(frame.end(), packet.begin(), packet.end());

    std::lock_guard<std::mutex> lock(mWriteMutex);
    if (!mFd.ok()) {
        LOG(ERROR) << "Write while closed";
        return false;
    }
    for (int attempt = 0; attempt < kWriteAttempts; ++attempt) {
        const ssize_t ret = TEMP_FAILURE_RETRY(::write(mFd.get(), frame.data(), frame.size()));
        if (ret == static_cast<ssize_t>(frame.size())) {
            return true;
        }
        if (ret < 0) {
            PLOG(ERROR) << "write failed";
            return false;
        }
        if (ret > 0) {
            LOG(ERROR) << "Short write " << ret << "/" << frame.size();
            return false;
        }
        // 0 means the driver tx queue is full.
        std::this_thread::sleep_for(kWriteRetryDelay);
    }
    LOG(ERROR) << "Driver tx queue stayed full";
    return false;
}

std::optional<uint8_t> BluetoothHci::sendVendorCommand(uint16_t opcode,
                                                       const std::vector<uint8_t>& params) {
    std::vector<uint8_t> packet = {static_cast<uint8_t>(opcode & 0xff),
                                   static_cast<uint8_t>(opcode >> 8),
                                   static_cast<uint8_t>(params.size())};
    packet.insert(packet.end(), params.begin(), params.end());

    std::unique_lock<std::mutex> lock(mCallbackMutex);
    mPendingOpcode = opcode;
    mPendingStatus.reset();
    lock.unlock();

    const bool written = write(kTypeCommand, packet);

    lock.lock();
    if (!written ||
        !mCommandCv.wait_for(lock, kCommandTimeout, [this] { return mPendingStatus.has_value(); })) {
        mPendingOpcode.reset();
        LOG(ERROR) << StringPrintf("No response to command 0x%04x", opcode);
        return std::nullopt;
    }
    const uint8_t status = *mPendingStatus;
    mPendingStatus.reset();
    return status;
}

bool BluetoothHci::configureController() {
    // Same feature config libbt-vendor-hisi sends on hi1102a (log 0, 32k clock 0, no flags).
    // The firmware answers 0x0c and the stock vendor lib ignores the status as well.
    std::optional<uint8_t> status =
            sendVendorCommand(kOpcodeFeatureConfig, {0x04, 0x00, 0x33, 0x00, 0x00, 0x00});
    if (!status.has_value()) {
        return false;
    }
    LOG(INFO) << StringPrintf("Feature config status 0x%02x", *status);

    const std::optional<std::array<uint8_t, 6>> addr = readBdAddr();
    if (!addr.has_value()) {
        LOG(WARNING) << "No factory address, keeping the controller default";
        return true;
    }

    // The controller takes the address least significant byte first.
    status = sendVendorCommand(kOpcodeWriteBdAddr,
                               std::vector<uint8_t>(addr->rbegin(), addr->rend()));
    if (!status.has_value()) {
        return false;
    }
    if (*status != 0) {
        LOG(ERROR) << StringPrintf("Write address status 0x%02x", *status);
        return false;
    }
    LOG(INFO) << StringPrintf("Address set to **:**:**:%02X:%02X:%02X", (*addr)[3], (*addr)[4],
                              (*addr)[5]);
    return true;
}

}  // namespace aidl::android::hardware::bluetooth::ppa
