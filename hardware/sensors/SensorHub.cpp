/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SensorHub"

#include "SensorHub.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <ctime>
#include <unordered_set>
#include <utility>

namespace android::hardware::sensors::V1_0::ppa {

namespace {

constexpr const char* kSensorHubDevice = "/dev/sensorhub";
constexpr const char* kMotionHubDevice = "/dev/motionhub";
constexpr const char* kSensorListPath = "/sys/devices/platform/huawei_sensor/sensor_list_info";
constexpr const char* kLibSensorVerPath = "/sys/class/sensors/libsensor_ver";
constexpr const char* kMagCalibMethodPath = "/sys/class/sensors/mag_sensor/calibrate_method";
constexpr const char* kWakeLockPath = "/sys/power/wake_lock";
constexpr const char* kWakeUnlockPath = "/sys/power/wake_unlock";
constexpr const char* kWakeLockName = "ppa_sensors_hal";
constexpr const char* kWakeLockTimed = "ppa_sensors_hal 1000000000";

constexpr size_t kMaxQueueSize = 4096;
constexpr int32_t kMaxPollBatch = 128;
constexpr int32_t kMaxSoftwareLatencyMs = 1000;
constexpr size_t kReadBufSize = 1024;
constexpr size_t kMotionReadBufSize = 1036;
constexpr size_t kMotionHeaderSize = 12;
constexpr size_t kMaxValueCount = 16;
constexpr int32_t kPocketProxPeriodMs = 50;
constexpr int32_t kPocketProxTimeoutMs = 150;

constexpr unsigned int kShbMagic = 0xB1;
constexpr unsigned long kShbIoctlEnable = _IOW(kShbMagic, 0x01, short);
constexpr unsigned long kShbIoctlDisable = _IOW(kShbMagic, 0x02, short);
constexpr unsigned long kShbIoctlDelay = _IOW(kShbMagic, 0x03, short);
constexpr unsigned long kShbIoctlBatch = _IOR(kShbMagic, 0x04, short);
constexpr unsigned long kShbIoctlFlush = _IOR(kShbMagic, 0x05, short);

constexpr unsigned long kMhbIoctlMotionStart = _IOW(kShbMagic, 0x01, short);
constexpr unsigned long kMhbIoctlMotionStop = _IOW(kShbMagic, 0x02, short);

constexpr uint32_t kReportingModeMask = 0xEu;

struct IoctlPara {
    int32_t shbtype;
    union {
        int32_t delay_ms;
        struct {
            int32_t period_ms;
            int32_t timeout_ms;
            int32_t flags;
        } batch;
    };
};

// Matches kernel drivers/huawei_platform/inputhub/kirin710/sensor_detect.h.
struct KernelSensorListInfo {
    char name[50];
    char vendor[50];
    int32_t version;
    int32_t maxRange;
    int32_t resolution;
    int32_t power;
    int32_t minDelay;
    uint32_t fifoReservedEventCount;
    uint32_t fifoMaxEventCount;
    int32_t maxDelay;
    uint32_t flags;
};
static_assert(sizeof(KernelSensorListInfo) == 136, "Unexpected KernelSensorListInfo size");

SensorStatus clampAccuracy(int32_t raw) {
    if (raw < 0) return SensorStatus::NO_CONTACT;
    if (raw > 3) return SensorStatus::ACCURACY_HIGH;
    return static_cast<SensorStatus>(raw);
}

std::string safeString(const char* buf, size_t maxLen) {
    size_t len = strnlen(buf, maxLen);
    return std::string(buf, len);
}

}  // namespace

SensorHub::SensorHub(AlsLuxCallback alsLuxCb) : alsLuxCb_(std::move(alsLuxCb)) {}

SensorHub::~SensorHub() {
    stop();
}

bool SensorHub::init() {
    fd_ = open(kSensorHubDevice, O_RDONLY | O_CLOEXEC);
    if (fd_ < 0) {
        PLOG(ERROR) << "Failed to open " << kSensorHubDevice;
        return false;
    }

    motionFd_ = open(kMotionHubDevice, O_RDONLY | O_CLOEXEC);
    if (motionFd_ < 0) {
        PLOG(WARNING) << "Failed to open " << kMotionHubDevice << "; motion gestures disabled";
    }

    wakeLockFd_ = open(kWakeLockPath, O_WRONLY | O_CLOEXEC);
    wakeUnlockFd_ = open(kWakeUnlockPath, O_WRONLY | O_CLOEXEC);
    if (wakeLockFd_ < 0 || wakeUnlockFd_ < 0) {
        PLOG(WARNING) << "Wake lock sysfs unavailable; wakeup sensors will rely on kernel wakelock";
        wakeLockWarned_ = true;
    }

    loadAccConvertCoff();
    loadSensorList();

    running_.store(true);
    readerThread_ = std::thread(&SensorHub::readerLoop, this);
    if (motionFd_ >= 0) {
        motionReaderThread_ = std::thread(&SensorHub::motionReaderLoop, this);
    }
    return true;
}

void SensorHub::stop() {
    bool expected = true;
    if (running_.compare_exchange_strong(expected, false)) {
        if (fd_ >= 0) {
            close(fd_);
            fd_ = -1;
        }
        if (motionFd_ >= 0) {
            close(motionFd_);
            motionFd_ = -1;
        }
        queueCv_.notify_all();
        proxCv_.notify_all();
        if (readerThread_.joinable()) {
            readerThread_.join();
        }
        if (motionReaderThread_.joinable()) {
            motionReaderThread_.join();
        }
    }

    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (wakeLockHeld_) {
            releaseWakeLockLocked();
        }
    }

    if (wakeLockFd_ >= 0) {
        close(wakeLockFd_);
        wakeLockFd_ = -1;
    }
    if (wakeUnlockFd_ >= 0) {
        close(wakeUnlockFd_);
        wakeUnlockFd_ = -1;
    }
}

void SensorHub::loadAccConvertCoff() {
    // The node holds a raw int32, not text.
    std::string content;
    int32_t ver = 0;
    if (android::base::ReadFileToString(kLibSensorVerPath, &content) &&
        content.size() >= sizeof(ver)) {
        std::memcpy(&ver, content.data(), sizeof(ver));
        accConvertCoff_ = (ver > 14) ? 1000.0f : 1.0f;
        LOG(INFO) << "libsensor_ver=" << ver << ", accConvertCoff=" << accConvertCoff_;
    } else {
        accConvertCoff_ = 1000.0f;
        LOG(WARNING) << "Could not read " << kLibSensorVerPath << ", defaulting accConvertCoff=1000";
    }
}

void SensorHub::applySysfsOverrides(SensorDescriptor* desc) {
    if (desc->sysfsInfoPath == nullptr) {
        return;
    }

    int fd = open(desc->sysfsInfoPath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return;
    }

    KernelSensorListInfo info{};
    ssize_t n = read(fd, &info, sizeof(info));
    close(fd);
    if (n != static_cast<ssize_t>(sizeof(info))) {
        return;
    }

    std::string name = safeString(info.name, sizeof(info.name));
    if (!name.empty()) {
        desc->name = name;
    }
    std::string vendor = safeString(info.vendor, sizeof(info.vendor));
    if (!vendor.empty()) {
        desc->vendor = vendor;
    }
    if (info.version != -1) {
        desc->version = info.version;
    }
    if (info.resolution != -1) {
        desc->resolution = static_cast<float>(info.resolution) / 1000.0f;
    }
    if (info.power != -1) {
        desc->power = static_cast<float>(info.power) / 1000.0f;
    }
    if (info.minDelay != -1) {
        desc->minDelay = info.minDelay;
    }
    if (info.maxDelay != -1) {
        desc->maxDelay = info.maxDelay;
    }
    if (info.flags != static_cast<uint32_t>(-1)) {
        desc->flags = info.flags;
    }

    if (desc->handle != kHandleAccelerometer) {
        if (info.fifoReservedEventCount != static_cast<uint32_t>(-1)) {
            desc->fifoReservedEventCount = info.fifoReservedEventCount;
        }
        if (info.fifoMaxEventCount != static_cast<uint32_t>(-1)) {
            desc->fifoMaxEventCount = info.fifoMaxEventCount;
        }
    } else {
        desc->fifoReservedEventCount = 0;
        desc->fifoMaxEventCount = 0;
    }
}

void SensorHub::loadSensorList() {
    std::unordered_set<uint16_t> exposedHandles;
    bool haveSysfsList = false;

    int fd = open(kSensorListPath, O_RDONLY | O_CLOEXEC);
    if (fd >= 0) {
        uint16_t buf[64]{};
        ssize_t n = read(fd, buf, sizeof(buf));
        close(fd);
        if (n >= 2) {
            uint16_t count = buf[0];
            size_t available = static_cast<size_t>(n / sizeof(uint16_t)) - 1;
            size_t num = std::min(static_cast<size_t>(count), available);
            for (size_t i = 0; i < num; ++i) {
                exposedHandles.insert(buf[1 + i]);
            }
            haveSysfsList = !exposedHandles.empty();
        }
    }

    std::string magCalib;
    bool magVerBump = android::base::ReadFileToString(kMagCalibMethodPath, &magCalib) &&
                      !magCalib.empty() && magCalib[0] == '2';

    sensorInfos_.clear();
    sensorsByHandle_.clear();
    handleByHubType_.clear();
    motionRefCounts_.clear();

    bool hasAccel = !haveSysfsList ||
                    exposedHandles.find(static_cast<uint16_t>(kHandleAccelerometer)) !=
                            exposedHandles.end();

    for (const auto& entry : kDefaultSensors) {
        if (entry.source == SensorSource::kMotionHub) {
            if (motionFd_ < 0) {
                continue;
            }
        } else if (entry.requireSysfsList) {
            if (haveSysfsList && exposedHandles.find(static_cast<uint16_t>(entry.handle)) ==
                                         exposedHandles.end()) {
                continue;
            }
        } else if (!hasAccel) {
            continue;
        }

        SensorDescriptor desc{
                .handle = entry.handle,
                .hubType = entry.hubType,
                .androidType = entry.androidType,
                .source = entry.source,
                .name = entry.name,
                .vendor = entry.vendor,
                .version = entry.version,
                .typeAsString = entry.typeAsString,
                .requiredPermission = entry.requiredPermission,
                .maxRange = entry.maxRange,
                .resolution = entry.resolution,
                .power = entry.power,
                .minDelay = entry.minDelay,
                .maxDelay = entry.maxDelay,
                .fifoReservedEventCount = entry.fifoReservedEventCount,
                .fifoMaxEventCount = entry.fifoMaxEventCount,
                .flags = entry.flags,
                .sysfsInfoPath = entry.sysfsInfoPath,
        };

        applySysfsOverrides(&desc);
        if (desc.handle == kHandleMagneticField && magVerBump) {
            desc.version += 1000;
        }

        SensorInfo info{};
        info.sensorHandle = desc.handle;
        info.name = desc.name;
        info.vendor = desc.vendor;
        info.version = desc.version;
        info.type = static_cast<SensorType>(desc.androidType);
        info.typeAsString = desc.typeAsString;
        info.maxRange = desc.maxRange;
        info.resolution = desc.resolution;
        info.power = desc.power;
        info.minDelay = desc.minDelay;
        info.fifoReservedEventCount = desc.fifoReservedEventCount;
        info.fifoMaxEventCount = desc.fifoMaxEventCount;
        info.requiredPermission = desc.requiredPermission;
        info.maxDelay = desc.maxDelay;
        info.flags = desc.flags;

        int32_t defaultPeriodMs = (desc.minDelay > 0) ? std::max(desc.minDelay / 1000, 10) : 200;

        SensorState state{};
        state.desc = desc;
        state.active = false;
        state.periodMs = defaultPeriodMs;
        state.timeoutMs = 0;

        sensorInfos_.push_back(std::move(info));
        if (desc.source == SensorSource::kSensorHub) {
            handleByHubType_[desc.hubType] = desc.handle;
        }
        sensorsByHandle_[desc.handle] = std::move(state);
    }

    LOG(INFO) << "Loaded " << sensorInfos_.size() << " sensors";
}

bool SensorHub::hasHandle(int32_t handle) const {
    std::lock_guard<std::mutex> lock(stateMutex_);
    return sensorsByHandle_.find(handle) != sensorsByHandle_.end();
}

int SensorHub::sendIoctl(unsigned long cmd, void* arg) {
    if (fd_ < 0) {
        return -ENODEV;
    }
    if (ioctl(fd_, cmd, arg) < 0) {
        return -errno;
    }
    return 0;
}

int SensorHub::sendDelay(uint16_t hubType, int32_t delayMs) {
    IoctlPara para{};
    para.shbtype = static_cast<int32_t>(hubType);
    para.delay_ms = delayMs;
    return sendIoctl(kShbIoctlDelay, &para);
}

int SensorHub::sendBatch(uint16_t hubType, int32_t periodMs, int32_t timeoutMs) {
    IoctlPara para{};
    para.shbtype = static_cast<int32_t>(hubType);
    para.batch.period_ms = periodMs;
    para.batch.timeout_ms = timeoutMs;
    para.batch.flags = 0;
    return sendIoctl(kShbIoctlBatch, &para);
}

int SensorHub::sendDisable(uint16_t hubType) {
    IoctlPara para{};
    para.shbtype = static_cast<int32_t>(hubType);
    return sendIoctl(kShbIoctlDisable, &para);
}

int SensorHub::sendMotionIoctl(unsigned long cmd, int32_t motionType) {
    if (motionFd_ < 0) {
        return -ENODEV;
    }
    if (ioctl(motionFd_, cmd, &motionType) < 0) {
        return -errno;
    }
    return 0;
}

Result SensorHub::activate(int32_t handle, bool enabled) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sensorsByHandle_.find(handle);
    if (it == sensorsByHandle_.end()) {
        return Result::BAD_VALUE;
    }

    SensorState& state = it->second;
    if (state.desc.source == SensorSource::kMotionHub) {
        if (state.active == enabled) {
            return Result::OK;
        }
        int32_t& refCount = motionRefCounts_[state.desc.hubType];
        int rc = 0;
        if (enabled) {
            if (refCount == 0) {
                rc = sendMotionIoctl(kMhbIoctlMotionStart, static_cast<int32_t>(state.desc.hubType));
            }
            if (rc == 0) {
                ++refCount;
                state.active = true;
            }
        } else {
            state.active = false;
            if (refCount > 0 && --refCount == 0) {
                rc = sendMotionIoctl(kMhbIoctlMotionStop, static_cast<int32_t>(state.desc.hubType));
            }
        }
        if (rc != 0) {
            LOG(ERROR) << "motion activate(handle=" << handle << ", enabled=" << enabled
                       << ") failed: " << strerror(-rc);
            return Result::BAD_VALUE;
        }
        return Result::OK;
    }

    int rc = 0;
    if (enabled) {
        if (handle == kHandleProximity) {
            bool restart = false;
            {
                std::lock_guard<std::mutex> plock(proxMutex_);
                fwkProxActive_ = true;
                if (!state.active) {
                    restart = internalProxActive_;
                    if (!restart) {
                        proxNear_ = false;
                    }
                }
            }
            // The pocket check consumed the initial sample, reopen to get another one.
            if (restart) {
                (void)sendDisable(state.desc.hubType);
            }
        }
        IoctlPara enablePara{};
        enablePara.shbtype = static_cast<int32_t>(state.desc.hubType);
        (void)sendIoctl(kShbIoctlEnable, &enablePara);

        if (handle != kHandleAccelerometer && state.desc.fifoMaxEventCount > 0 &&
            state.timeoutMs > 0) {
            rc = sendBatch(state.desc.hubType, state.periodMs, state.timeoutMs);
        } else {
            rc = sendDelay(state.desc.hubType, state.periodMs);
        }
        if (rc == 0) {
            state.active = true;
        } else if (handle == kHandleProximity) {
            std::lock_guard<std::mutex> plock(proxMutex_);
            fwkProxActive_ = false;
        }
    } else {
        bool skipDisable = false;
        if (handle == kHandleProximity) {
            std::lock_guard<std::mutex> plock(proxMutex_);
            fwkProxActive_ = false;
            skipDisable = internalProxActive_;
        }
        if (!skipDisable) {
            rc = sendDisable(state.desc.hubType);
        }
        state.active = false;
    }

    if (rc != 0) {
        LOG(ERROR) << "activate(handle=" << handle << ", enabled=" << enabled
                   << ") failed: " << strerror(-rc);
        return Result::BAD_VALUE;
    }
    return Result::OK;
}

Result SensorHub::batch(int32_t handle, int64_t samplingPeriodNs, int64_t maxReportLatencyNs) {
    if (samplingPeriodNs < 0 || maxReportLatencyNs < 0) {
        return Result::BAD_VALUE;
    }

    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sensorsByHandle_.find(handle);
    if (it == sensorsByHandle_.end()) {
        return Result::BAD_VALUE;
    }

    SensorState& state = it->second;
    if (state.desc.source == SensorSource::kMotionHub) {
        return Result::OK;
    }

    int32_t periodMs =
            static_cast<int32_t>(std::min<int64_t>(samplingPeriodNs / 1000000LL, INT32_MAX));
    int32_t timeoutMs =
            static_cast<int32_t>(std::min<int64_t>(maxReportLatencyNs / 1000000LL, INT32_MAX));

    if (state.desc.maxDelay > 0) {
        int32_t maxMs = state.desc.maxDelay / 1000;
        if (periodMs > maxMs) {
            periodMs = maxMs;
        }
    }
    if (state.desc.minDelay > 0) {
        int32_t minMs = state.desc.minDelay / 1000;
        if (periodMs < minMs) {
            periodMs = minMs;
        }
    }

    if (handle == kHandleAccelerometer || state.desc.fifoMaxEventCount == 0) {
        // No usable hub fifo: honor the report latency by holding events in poll() instead.
        int32_t swLatencyMs = isWakeupSensor(state.desc.flags)
                                      ? 0
                                      : std::min(timeoutMs, kMaxSoftwareLatencyMs);
        {
            std::lock_guard<std::mutex> qlock(queueMutex_);
            swLatencyMsByHandle_[handle] = swLatencyMs;
        }
        timeoutMs = 0;
    } else if (periodMs > 0 && timeoutMs > 0) {
        int32_t maxTimeout = static_cast<int32_t>(state.desc.fifoMaxEventCount) * periodMs;
        if (timeoutMs > maxTimeout) {
            timeoutMs = maxTimeout;
        }
    }

    state.periodMs = periodMs;
    state.timeoutMs = timeoutMs;

    if (!state.active) {
        return Result::OK;
    }

    int rc = 0;
    if (handle != kHandleAccelerometer && state.desc.fifoMaxEventCount > 0 && timeoutMs > 0) {
        rc = sendBatch(state.desc.hubType, periodMs, timeoutMs);
    } else {
        rc = sendDelay(state.desc.hubType, periodMs);
    }

    if (rc != 0) {
        LOG(ERROR) << "batch(handle=" << handle << ", periodMs=" << periodMs
                   << ", timeoutMs=" << timeoutMs << ") failed: " << strerror(-rc);
        return Result::BAD_VALUE;
    }
    return Result::OK;
}

Result SensorHub::flush(int32_t handle) {
    std::lock_guard<std::mutex> lock(stateMutex_);
    auto it = sensorsByHandle_.find(handle);
    if (it == sensorsByHandle_.end()) {
        return Result::BAD_VALUE;
    }

    const SensorState& state = it->second;
    // One-shot sensors must reject flush per Android Sensors HAL 1.0 spec.
    if (isOneShotSensor(state.desc.flags) || state.desc.minDelay < 0 || !state.active) {
        return Result::BAD_VALUE;
    }

    IoctlPara para{};
    para.shbtype = static_cast<int32_t>(state.desc.hubType);
    int rc = sendIoctl(kShbIoctlFlush, &para);
    if (rc != 0) {
        LOG(ERROR) << "flush(handle=" << handle << ") failed: " << strerror(-rc);
        return Result::BAD_VALUE;
    }
    return Result::OK;
}

void SensorHub::cancelPoll() {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        ++pollGen_;
    }
    queueCv_.notify_all();
}

int SensorHub::poll(int32_t maxCount, std::vector<Event>* outEvents) {
    if (maxCount <= 0 || outEvents == nullptr) {
        return -EINVAL;
    }
    int32_t limit = std::min(maxCount, kMaxPollBatch);

    std::unique_lock<std::mutex> lock(queueMutex_);
    if (wakeLockHeld_ && pendingWakeupCount_ == 0) {
        releaseWakeLockLocked();
    }

    const uint64_t gen = pollGen_;
    queueCv_.wait(lock, [this, gen]() {
        return !eventQueue_.empty() || !running_.load() || pollGen_ != gen;
    });
    while (running_.load() && pollGen_ == gen && !eventQueue_.empty() &&
           static_cast<int32_t>(eventQueue_.size()) < limit &&
           std::chrono::steady_clock::now() < deliverDeadline_) {
        queueCv_.wait_until(lock, deliverDeadline_);
    }

    if (!running_.load()) {
        return -EINTR;
    }
    if (pollGen_ != gen) {
        outEvents->clear();
        return 0;
    }

    outEvents->clear();
    outEvents->reserve(static_cast<size_t>(limit));

    while (!eventQueue_.empty() && static_cast<int32_t>(outEvents->size()) < limit) {
        Event ev = eventQueue_.front();
        eventQueue_.pop_front();
        if (ev.sensorType != SensorType::META_DATA) {
            auto it = sensorsByHandle_.find(ev.sensorHandle);
            if (it != sensorsByHandle_.end() && isWakeupSensor(it->second.desc.flags) &&
                pendingWakeupCount_ > 0) {
                --pendingWakeupCount_;
            }
        }
        outEvents->push_back(ev);
    }
    if (!eventQueue_.empty()) {
        deliverDeadline_ = std::chrono::steady_clock::now();
    }

    return static_cast<int>(outEvents->size());
}

void SensorHub::readerLoop() {
    uint8_t buf[kReadBufSize];
    int backoffMs = 0;

    while (running_.load()) {
        ssize_t n = read(fd_, buf, sizeof(buf));
        if (n < 0) {
            int err = errno;
            if (!running_.load()) {
                break;
            }
            if (err == EINTR) {
                continue;
            }
            backoffMs = (backoffMs == 0) ? 10 : std::min(backoffMs * 2, 100);
            LOG(WARNING) << "read(/dev/sensorhub) failed: " << strerror(err);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            continue;
        }

        if (n == 0) {
            if (!running_.load()) {
                break;
            }
            // Kernel returns 0 on signal, buffer clear, or recovery; back off instead of spinning.
            backoffMs = (backoffMs == 0) ? 10 : std::min(backoffMs * 2, 100);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            continue;
        }

        backoffMs = 0;

        Event ev{};
        bool isWakeup = false;
        if (!parsePacket(buf, static_cast<size_t>(n), &ev, &isWakeup)) {
            continue;
        }

        enqueueEvent(ev, isWakeup);
    }
}

void SensorHub::enqueueEvent(const Event& ev, bool isWakeup) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        if (eventQueue_.size() >= kMaxQueueSize) {
            // Drop oldest non-wakeup event if queue backs up.
            auto dropIt = eventQueue_.begin();
            while (dropIt != eventQueue_.end()) {
                auto sit = sensorsByHandle_.find(dropIt->sensorHandle);
                bool dropWakeup = (dropIt->sensorType != SensorType::META_DATA &&
                                   sit != sensorsByHandle_.end() &&
                                   isWakeupSensor(sit->second.desc.flags));
                if (!dropWakeup) {
                    break;
                }
                ++dropIt;
            }
            if (dropIt != eventQueue_.end()) {
                eventQueue_.erase(dropIt);
            } else {
                eventQueue_.pop_front();
                if (pendingWakeupCount_ > 0) {
                    --pendingWakeupCount_;
                }
            }
        }

        if (isWakeup) {
            ++pendingWakeupCount_;
            acquireWakeLockLocked();
        }
        int32_t latencyMs = 0;
        if (!isWakeup && ev.sensorType != SensorType::META_DATA) {
            auto lit = swLatencyMsByHandle_.find(ev.sensorHandle);
            if (lit != swLatencyMsByHandle_.end()) {
                latencyMs = lit->second;
            }
        }
        auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(latencyMs);
        if (eventQueue_.empty() || deadline < deliverDeadline_) {
            deliverDeadline_ = deadline;
        }
        eventQueue_.push_back(ev);
    }
    queueCv_.notify_one();
}

bool SensorHub::isPocketBlocked() {
    uint64_t startSeq = 0;
    {
        std::lock_guard<std::mutex> slock(stateMutex_);
        if (sensorsByHandle_.find(kHandleProximity) == sensorsByHandle_.end()) {
            return false;
        }
        {
            std::lock_guard<std::mutex> plock(proxMutex_);
            if (fwkProxActive_) {
                return proxNear_;
            }
            startSeq = proxSeq_;
            internalProxActive_ = true;
        }

        IoctlPara enablePara{};
        enablePara.shbtype = kHubProximity;
        (void)sendIoctl(kShbIoctlEnable, &enablePara);
        if (sendDelay(kHubProximity, kPocketProxPeriodMs) != 0) {
            std::lock_guard<std::mutex> plock(proxMutex_);
            internalProxActive_ = false;
            return false;
        }
    }

    bool blocked = false;
    {
        std::unique_lock<std::mutex> plock(proxMutex_);
        proxCv_.wait_for(plock, std::chrono::milliseconds(kPocketProxTimeoutMs),
                         [this, startSeq]() {
                             return proxSeq_ != startSeq || !running_.load();
                         });
        if (proxSeq_ != startSeq) {
            blocked = proxNear_;
        }
    }

    {
        std::lock_guard<std::mutex> slock(stateMutex_);
        bool disableHw = false;
        {
            std::lock_guard<std::mutex> plock(proxMutex_);
            internalProxActive_ = false;
            disableHw = !fwkProxActive_;
        }
        if (disableHw) {
            (void)sendDisable(kHubProximity);
        }
    }
    return blocked;
}

void SensorHub::motionReaderLoop() {
    uint8_t buf[kMotionReadBufSize];
    int backoffMs = 0;

    while (running_.load()) {
        ssize_t n = read(motionFd_, buf, sizeof(buf));
        if (n < 0) {
            int err = errno;
            if (!running_.load()) {
                break;
            }
            if (err == EINTR) {
                continue;
            }
            backoffMs = (backoffMs == 0) ? 10 : std::min(backoffMs * 2, 100);
            LOG(WARNING) << "read(/dev/motionhub) failed: " << strerror(err);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            continue;
        }

        if (n == 0) {
            if (!running_.load()) {
                break;
            }
            backoffMs = (backoffMs == 0) ? 10 : std::min(backoffMs * 2, 100);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            continue;
        }

        backoffMs = 0;

        if (static_cast<size_t>(n) < kMotionHeaderSize) {
            continue;
        }

        int64_t timestamp = 0;
        std::memcpy(&timestamp, buf, sizeof(timestamp));
        uint8_t motionType = buf[8];
        uint8_t motionResult = buf[9];
        int8_t motionStatus = static_cast<int8_t>(buf[10]);

        if (motionType != kMotionPickup || motionResult == 0) {
            continue;
        }

        bool hasActiveListener = false;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            for (const auto& [handle, state] : sensorsByHandle_) {
                (void)handle;
                if (state.desc.source == SensorSource::kMotionHub &&
                    state.desc.hubType == motionType && state.active) {
                    hasActiveListener = true;
                    break;
                }
            }
        }
        if (!hasActiveListener) {
            continue;
        }

        if (isPocketBlocked()) {
            LOG(INFO) << "motionhub pickup suppressed by proximity";
            std::lock_guard<std::mutex> lock(stateMutex_);
            if (motionRefCounts_[motionType] > 0) {
                (void)sendMotionIoctl(kMhbIoctlMotionStop, static_cast<int32_t>(motionType));
                (void)sendMotionIoctl(kMhbIoctlMotionStart, static_cast<int32_t>(motionType));
            }
            continue;
        }

        LOG(INFO) << "motionhub pickup: result=" << static_cast<int>(motionResult)
                  << " status=" << static_cast<int>(motionStatus);

        std::vector<std::pair<int32_t, int32_t>> fired;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            for (auto& [handle, state] : sensorsByHandle_) {
                if (state.desc.source == SensorSource::kMotionHub &&
                    state.desc.hubType == motionType && state.active) {
                    fired.emplace_back(handle, state.desc.androidType);
                    state.active = false;
                    int32_t& refCount = motionRefCounts_[motionType];
                    if (refCount > 0) {
                        --refCount;
                    }
                }
            }
            if (!fired.empty() && motionRefCounts_[motionType] == 0) {
                (void)sendMotionIoctl(kMhbIoctlMotionStop, static_cast<int32_t>(motionType));
            }
        }

        int64_t ts = (timestamp > 0) ? timestamp : bootTimeNs();
        for (const auto& [handle, androidType] : fired) {
            Event ev{};
            ev.sensorHandle = handle;
            ev.sensorType = static_cast<SensorType>(androidType);
            ev.timestamp = ts;
            ev.u.scalar = 1.0f;
            enqueueEvent(ev, true);
        }
    }
}

bool SensorHub::parsePacket(const uint8_t* buf, size_t len, Event* outEvent, bool* isWakeup) {
    constexpr size_t kHeaderSize = sizeof(int64_t) + sizeof(uint16_t) + sizeof(uint16_t);
    if (len < kHeaderSize) {
        return false;
    }

    int64_t timestamp = 0;
    uint16_t hubType = 0;
    uint16_t payloadLen = 0;
    std::memcpy(&timestamp, buf, sizeof(timestamp));
    std::memcpy(&hubType, buf + 8, sizeof(hubType));
    std::memcpy(&payloadLen, buf + 10, sizeof(payloadLen));

    if (payloadLen > kMaxValueCount * sizeof(int32_t) || kHeaderSize + payloadLen > len) {
        return false;
    }

    int32_t v[kMaxValueCount]{};
    if (payloadLen > 0) {
        std::memcpy(v, buf + kHeaderSize, payloadLen);
    }

    *isWakeup = false;
    *outEvent = {};

    if (hubType == kHubAdditionalInfo) {
        return false;
    }

    if (hubType == kHubMetaData) {
        if (payloadLen < sizeof(int32_t)) {
            return false;
        }
        uint16_t flushedHubType = static_cast<uint16_t>(v[0]);
        auto it = handleByHubType_.find(flushedHubType);
        if (it == handleByHubType_.end()) {
            return false;
        }
        outEvent->sensorHandle = it->second;
        outEvent->sensorType = SensorType::META_DATA;
        outEvent->timestamp = 0;
        outEvent->u.meta.what = MetaDataEventType::META_DATA_FLUSH_COMPLETE;
        return true;
    }

    auto hit = handleByHubType_.find(hubType);
    if (hit == handleByHubType_.end()) {
        return false;
    }
    int32_t handle = hit->second;
    auto sit = sensorsByHandle_.find(handle);
    if (sit == sensorsByHandle_.end()) {
        return false;
    }
    const SensorDescriptor& desc = sit->second.desc;

    outEvent->sensorHandle = handle;
    outEvent->sensorType = static_cast<SensorType>(desc.androidType);
    outEvent->timestamp = timestamp;
    *isWakeup = isWakeupSensor(desc.flags);

    switch (hubType) {
        case kHubAccelerometer: {
            if (v[0] == 0 && v[1] == 0 && v[2] == 0) {
                return false;
            }
            const float scale = 0.0095768f / accConvertCoff_;
            outEvent->u.vec3.x = static_cast<float>(v[0]) * scale;
            outEvent->u.vec3.y = static_cast<float>(v[1]) * scale;
            outEvent->u.vec3.z = static_cast<float>(v[2]) * scale;
            outEvent->u.vec3.status = SensorStatus::ACCURACY_HIGH;
            break;
        }
        case kHubMagnetic: {
            constexpr float kMagScale = 0.0625f;
            outEvent->u.vec3.x = static_cast<float>(v[0]) * kMagScale;
            outEvent->u.vec3.y = static_cast<float>(v[1]) * kMagScale;
            outEvent->u.vec3.z = static_cast<float>(v[2]) * kMagScale;
            outEvent->u.vec3.status = clampAccuracy(v[3]);
            break;
        }
        case kHubOrientation: {
            constexpr float kOrientScale = 0.01f;
            outEvent->u.vec3.x = static_cast<float>(v[0]) * kOrientScale;
            outEvent->u.vec3.y = static_cast<float>(v[1]) * kOrientScale;
            outEvent->u.vec3.z = static_cast<float>(v[2]) * kOrientScale;
            outEvent->u.vec3.status = clampAccuracy(v[3]);
            break;
        }
        case kHubLight: {
            const float lux = static_cast<float>(v[0]) * 0.1f;
            outEvent->u.scalar = lux;
            if (alsLuxCb_) {
                alsLuxCb_(static_cast<int32_t>(lux));
            }
            break;
        }
        case kHubProximity: {
            bool near = (v[0] == 0);
            bool forward = true;
            {
                std::lock_guard<std::mutex> plock(proxMutex_);
                proxNear_ = near;
                ++proxSeq_;
                forward = fwkProxActive_;
            }
            proxCv_.notify_all();
            if (!forward) {
                return false;
            }
            outEvent->u.scalar = static_cast<float>(v[0]) * 5.0f;
            break;
        }
        case kHubGravity:
        case kHubLinearAccelerate: {
            constexpr float kScale = 1e-4f;
            outEvent->u.vec3.x = static_cast<float>(v[0]) * kScale;
            outEvent->u.vec3.y = static_cast<float>(v[1]) * kScale;
            outEvent->u.vec3.z = static_cast<float>(v[2]) * kScale;
            outEvent->u.vec3.status = SensorStatus::ACCURACY_HIGH;
            break;
        }
        case kHubRotateVector:
        case kHubGeomagRotateVector: {
            constexpr float kQuatScale = 1e-6f;
            outEvent->u.data[0] = static_cast<float>(v[0]) * kQuatScale;
            outEvent->u.data[1] = static_cast<float>(v[1]) * kQuatScale;
            outEvent->u.data[2] = static_cast<float>(v[2]) * kQuatScale;
            outEvent->u.data[3] = static_cast<float>(v[3]) * kQuatScale;
            outEvent->u.data[4] = 0.0f;
            break;
        }
        case kHubHall: {
            outEvent->u.scalar = static_cast<float>(v[0]);
            break;
        }
        case kHubMagneticUncal: {
            constexpr float kMagScale = 0.0625f;
            outEvent->u.uncal.x = static_cast<float>(v[0]) * kMagScale;
            outEvent->u.uncal.y = static_cast<float>(v[1]) * kMagScale;
            outEvent->u.uncal.z = static_cast<float>(v[2]) * kMagScale;
            outEvent->u.uncal.x_bias = static_cast<float>(v[3]) * kMagScale;
            outEvent->u.uncal.y_bias = static_cast<float>(v[4]) * kMagScale;
            outEvent->u.uncal.z_bias = static_cast<float>(v[5]) * kMagScale;
            break;
        }
        case kHubSignificantMotion: {
            outEvent->timestamp = bootTimeNs();
            outEvent->u.scalar = 1.0f;
            // One-shot sensor: auto-disable in hub after firing.
            (void)activate(kHandleSignificantMotion, false);
            break;
        }
        case kHubStepDetector:
        case kHubTiltDetector: {
            outEvent->u.scalar = 1.0f;
            break;
        }
        case kHubStepCounter: {
            outEvent->u.stepCount = (v[0] > 0) ? static_cast<uint64_t>(v[0]) : 0ULL;
            break;
        }
        case kHubAccelerometerUncal: {
            if (v[0] == 0 && v[1] == 0 && v[2] == 0) {
                return false;
            }
            const float scale = 0.0095768f / accConvertCoff_;
            outEvent->u.uncal.x = static_cast<float>(v[0]) * scale;
            outEvent->u.uncal.y = static_cast<float>(v[1]) * scale;
            outEvent->u.uncal.z = static_cast<float>(v[2]) * scale;
            outEvent->u.uncal.x_bias = static_cast<float>(v[3]) * scale;
            outEvent->u.uncal.y_bias = static_cast<float>(v[4]) * scale;
            outEvent->u.uncal.z_bias = static_cast<float>(v[5]) * scale;
            break;
        }
        case kHubRpc: {
            for (size_t i = 0; i < 6; ++i) {
                outEvent->u.data[i] = static_cast<float>(v[i]);
            }
            break;
        }
        default:
            return false;
    }

    return true;
}

void SensorHub::acquireWakeLockLocked() {
    if (wakeLockFd_ < 0) {
        return;
    }
    // Use a 1s kernel timeout as a safety net while still releasing explicitly on next poll().
    ssize_t rc = write(wakeLockFd_, kWakeLockTimed, std::strlen(kWakeLockTimed));
    if (rc < 0) {
        if (!wakeLockWarned_) {
            PLOG(WARNING) << "Failed to acquire wake lock";
            wakeLockWarned_ = true;
        }
        return;
    }
    wakeLockHeld_ = true;
}

void SensorHub::releaseWakeLockLocked() {
    wakeLockHeld_ = false;
    if (wakeUnlockFd_ < 0) {
        return;
    }
    (void)write(wakeUnlockFd_, kWakeLockName, std::strlen(kWakeLockName));
}

int64_t SensorHub::bootTimeNs() {
    struct timespec ts{};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

bool SensorHub::isWakeupSensor(uint32_t flags) {
    return (flags & static_cast<uint32_t>(SensorFlagBits::WAKE_UP)) != 0;
}

bool SensorHub::isOneShotSensor(uint32_t flags) {
    return (flags & kReportingModeMask) == static_cast<uint32_t>(SensorFlagBits::ONE_SHOT_MODE);
}

}  // namespace android::hardware::sensors::V1_0::ppa
