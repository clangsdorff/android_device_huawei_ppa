/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "SensorsPpa"

#include "Sensors.h"

#include <android-base/logging.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <vector>

namespace android::hardware::sensors::V1_0::ppa {

namespace {

constexpr int64_t kCameraAlsPeriodNs = 200000000LL;

}  // namespace

Sensors::Sensors() : hub_([this](int32_t lux) { onAlsLuxUpdate(lux); }) {}

Sensors::~Sensors() {
    hub_.stop();
}

bool Sensors::init() {
    return hub_.init();
}

void Sensors::onAlsLuxUpdate(int32_t lux) {
    std::lock_guard<std::mutex> lock(alsOwnerMutex_);
    if (fwkAlsActive_ || camAlsActive_) {
        cachedAlsLux_.store(lux, std::memory_order_relaxed);
    }
}

Return<void> Sensors::getSensorsList(getSensorsList_cb _hidl_cb) {
    const auto& list = hub_.getSensorList();
    hidl_vec<SensorInfo> out;
    out.resize(list.size());
    for (size_t i = 0; i < list.size(); ++i) {
        out[i] = list[i];
    }
    _hidl_cb(out);
    return Void();
}

Return<Result> Sensors::setOperationMode(OperationMode mode) {
    return (mode == OperationMode::NORMAL) ? Result::OK : Result::INVALID_OPERATION;
}

Return<Result> Sensors::activate(int32_t sensorHandle, bool enabled) {
    if (sensorHandle == kHandleLight) {
        std::lock_guard<std::mutex> lock(alsOwnerMutex_);
        bool camActive = camAlsActive_;
        fwkAlsActive_ = enabled;
        if (camActive) {
            return Result::OK;
        }
        if (!enabled) {
            cachedAlsLux_.store(-1, std::memory_order_relaxed);
        }
        return hub_.activate(sensorHandle, enabled);
    }
    return hub_.activate(sensorHandle, enabled);
}

Return<void> Sensors::poll(int32_t maxCount, poll_cb _hidl_cb) {
    hidl_vec<Event> outEvents;
    hidl_vec<SensorInfo> dynamicSensorsAdded;

    std::unique_lock<std::mutex> lock(pollMutex_, std::try_to_lock);
    if (!lock.owns_lock()) {
        // A poll() left by a dead system_server still holds the lock. An error here makes
        // SensorService abort, so restart and let the framework reconnect.
        LOG(ERROR) << "poll() re-entry, restarting";
        _exit(EXIT_FAILURE);
    }

    if (maxCount <= 0) {
        _hidl_cb(Result::BAD_VALUE, outEvents, dynamicSensorsAdded);
        return Void();
    }

    std::vector<Event> events;
    int count = hub_.poll(maxCount, &events);
    if (count < 0) {
        Result err = (count == -EINVAL) ? Result::BAD_VALUE : Result::INVALID_OPERATION;
        _hidl_cb(err, outEvents, dynamicSensorsAdded);
        return Void();
    }

    outEvents.resize(static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        outEvents[static_cast<size_t>(i)] = events[static_cast<size_t>(i)];
    }

    _hidl_cb(Result::OK, outEvents, dynamicSensorsAdded);
    return Void();
}

Return<Result> Sensors::batch(int32_t sensorHandle, int64_t samplingPeriodNs,
                              int64_t maxReportLatencyNs) {
    return hub_.batch(sensorHandle, samplingPeriodNs, maxReportLatencyNs);
}

Return<Result> Sensors::flush(int32_t sensorHandle) {
    return hub_.flush(sensorHandle);
}

Return<Result> Sensors::injectSensorData(const Event& /*event*/) {
    return Result::INVALID_OPERATION;
}

Return<void> Sensors::registerDirectChannel(const SharedMemInfo& /*mem*/,
                                            registerDirectChannel_cb _hidl_cb) {
    _hidl_cb(Result::INVALID_OPERATION, -1);
    return Void();
}

Return<Result> Sensors::unregisterDirectChannel(int32_t /*channelHandle*/) {
    return Result::INVALID_OPERATION;
}

Return<void> Sensors::configDirectReport(int32_t /*sensorHandle*/, int32_t /*channelHandle*/,
                                         RateLevel /*rate*/, configDirectReport_cb _hidl_cb) {
    _hidl_cb(Result::INVALID_OPERATION, 0);
    return Void();
}

Return<int32_t> Sensors::getCalibrateTimeout(int32_t /*sensor_type*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::getSelftestTimeout(int32_t /*sensor_type*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::setCalibrate(int32_t /*sensor_type*/, int32_t /*command*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::getCalibrateResult(int32_t /*sensor_type*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::setSelftest(int32_t /*sensor_type*/, int32_t /*command*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::getSelftestResult(int32_t /*sensor_type*/) {
    return -ENOSYS;
}

Return<void> Sensors::getCalibrateType(int32_t /*sensor_type*/, int32_t /*command*/,
                                       getCalibrateType_cb _hidl_cb) {
    _hidl_cb(-ENOSYS, hidl_string());
    return Void();
}

Return<int32_t> Sensors::alsActivate(bool enabled) {
    std::lock_guard<std::mutex> lock(alsOwnerMutex_);
    bool fwkActive = fwkAlsActive_;
    camAlsActive_ = enabled;
    if (fwkActive) {
        return 0;
    }
    if (!enabled) {
        cachedAlsLux_.store(-1, std::memory_order_relaxed);
    }
    if (enabled) {
        if (hub_.batch(kHandleLight, kCameraAlsPeriodNs, 0) != Result::OK) {
            return -EINVAL;
        }
    }
    if (hub_.activate(kHandleLight, enabled) != Result::OK) {
        return -EINVAL;
    }
    return 0;
}

Return<int32_t> Sensors::getAlsLuxValue() {
    std::lock_guard<std::mutex> lock(alsOwnerMutex_);
    if (!camAlsActive_) {
        return -1;
    }
    return cachedAlsLux_.load(std::memory_order_relaxed);
}

Return<int32_t> Sensors::getAlsCalibrateThresholdFromMag() {
    return -ENOSYS;
}

Return<int32_t> Sensors::setCalibrateExtern(int32_t /*sensor_type*/, int32_t /*command*/,
                                            const hidl_vec<uint32_t>& /*data*/) {
    return -ENOSYS;
}

Return<void> Sensors::getCalibrateResultExtern(int32_t /*sensor_type*/,
                                               getCalibrateResultExtern_cb _hidl_cb) {
    hidl_vec<uint32_t> empty;
    _hidl_cb(-ENOSYS, empty, empty, empty, empty);
    return Void();
}

Return<int32_t> Sensors::colorActivate(bool /*enabled*/) {
    return -EINVAL;
}

Return<void> Sensors::getSensorData(int32_t /*sensor_type*/, getSensorData_cb _hidl_cb) {
    // No COLOR (0x10012), TOF (0x10013), or FLICKER (0x11170) hardware on PPA-LX2.
    hidl_vec<int32_t> empty;
    _hidl_cb(-1, empty);
    return Void();
}

Return<int32_t> Sensors::setPsExternalIrMode(int32_t /*mode*/) {
    return -ENOSYS;
}

Return<int32_t> Sensors::getPsExternalIrMode() {
    return -ENOSYS;
}

Return<bool> Sensors::SupportSensorFeature(int32_t /*feature*/) {
    return false;
}

Return<int32_t> Sensors::sensorActivate(int32_t handle, bool enabled, int64_t period_ns) {
    if (handle == kHandleLight) {
        std::lock_guard<std::mutex> lock(alsOwnerMutex_);
        bool fwkActive = fwkAlsActive_;
        camAlsActive_ = enabled;
        if (fwkActive) {
            return 0;
        }
        if (!enabled) {
            cachedAlsLux_.store(-1, std::memory_order_relaxed);
        }
        if (enabled) {
            int64_t period = (period_ns > 0) ? period_ns : kCameraAlsPeriodNs;
            if (hub_.batch(kHandleLight, period, 0) != Result::OK) {
                return -EINVAL;
            }
        }
        if (hub_.activate(kHandleLight, enabled) != Result::OK) {
            return -EINVAL;
        }
        return 0;
    }

    if (!hub_.hasHandle(handle)) {
        return -EINVAL;
    }
    return -EINVAL;
}

}  // namespace android::hardware::sensors::V1_0::ppa
