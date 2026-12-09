/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "SensorTable.h"

#include <android/hardware/sensors/1.0/types.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace android::hardware::sensors::V1_0::ppa {

class SensorHub {
  public:
    using AlsLuxCallback = std::function<void(int32_t lux)>;

    explicit SensorHub(AlsLuxCallback alsLuxCb);
    ~SensorHub();

    SensorHub(const SensorHub&) = delete;
    SensorHub& operator=(const SensorHub&) = delete;

    bool init();
    void stop();

    const std::vector<SensorInfo>& getSensorList() const { return sensorInfos_; }
    bool hasHandle(int32_t handle) const;

    Result activate(int32_t handle, bool enabled);
    Result batch(int32_t handle, int64_t samplingPeriodNs, int64_t maxReportLatencyNs);
    Result flush(int32_t handle);
    int poll(int32_t maxCount, std::vector<Event>* outEvents);
    void cancelPoll();

  private:
    struct SensorState {
        SensorDescriptor desc;
        bool active = false;
        int32_t periodMs = 200;
        int32_t timeoutMs = 0;
    };

    void loadSensorList();
    void loadAccConvertCoff();
    void applySysfsOverrides(SensorDescriptor* desc);

    int sendIoctl(unsigned long cmd, void* arg);
    int sendDelay(uint16_t hubType, int32_t delayMs);
    int sendBatch(uint16_t hubType, int32_t periodMs, int32_t timeoutMs);
    int sendDisable(uint16_t hubType);
    int sendMotionIoctl(unsigned long cmd, int32_t motionType);

    void readerLoop();
    void motionReaderLoop();
    bool isPocketBlocked();
    void enqueueEvent(const Event& ev, bool isWakeup);
    bool parsePacket(const uint8_t* buf, size_t len, Event* outEvent, bool* isWakeup);

    void acquireWakeLockLocked();
    void releaseWakeLockLocked();

    static int64_t bootTimeNs();
    static bool isWakeupSensor(uint32_t flags);
    static bool isOneShotSensor(uint32_t flags);

    AlsLuxCallback alsLuxCb_;
    int fd_ = -1;
    int motionFd_ = -1;
    int wakeLockFd_ = -1;
    int wakeUnlockFd_ = -1;
    bool wakeLockWarned_ = false;
    float accConvertCoff_ = 1000.0f;

    std::vector<SensorInfo> sensorInfos_;
    std::unordered_map<int32_t, SensorState> sensorsByHandle_;
    std::unordered_map<uint16_t, int32_t> handleByHubType_;
    std::unordered_map<uint16_t, int32_t> motionRefCounts_;

    mutable std::mutex stateMutex_;

    std::mutex proxMutex_;
    std::condition_variable proxCv_;
    bool proxNear_ = false;
    uint64_t proxSeq_ = 0;
    bool fwkProxActive_ = false;
    bool internalProxActive_ = false;

    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<Event> eventQueue_;
    uint64_t pollGen_ = 0;
    size_t pendingWakeupCount_ = 0;
    std::unordered_map<int32_t, int32_t> swLatencyMsByHandle_;
    std::chrono::steady_clock::time_point deliverDeadline_;
    bool wakeLockHeld_ = false;
    std::atomic<bool> running_{false};
    std::thread readerThread_;
    std::thread motionReaderThread_;
};

}  // namespace android::hardware::sensors::V1_0::ppa
