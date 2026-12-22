/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include "SensorHub.h"

#include <vendor/huawei/hardware/sensors/1.0/ISensors.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace android::hardware::sensors::V1_0::ppa {

using ::android::hardware::hidl_string;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;
using ::android::hardware::sensors::V1_0::Event;
using ::android::hardware::sensors::V1_0::OperationMode;
using ::android::hardware::sensors::V1_0::RateLevel;
using ::android::hardware::sensors::V1_0::Result;
using ::android::hardware::sensors::V1_0::SensorInfo;
using ::android::hardware::sensors::V1_0::SharedMemInfo;

class Sensors : public ::vendor::huawei::hardware::sensors::V1_0::ISensors {
  public:
    Sensors();
    ~Sensors() override;

    bool init();

    // android.hardware.sensors@1.0::ISensors
    Return<void> getSensorsList(getSensorsList_cb _hidl_cb) override;
    Return<Result> setOperationMode(OperationMode mode) override;
    Return<Result> activate(int32_t sensorHandle, bool enabled) override;
    Return<void> poll(int32_t maxCount, poll_cb _hidl_cb) override;
    Return<Result> batch(int32_t sensorHandle, int64_t samplingPeriodNs,
                         int64_t maxReportLatencyNs) override;
    Return<Result> flush(int32_t sensorHandle) override;
    Return<Result> injectSensorData(const Event& event) override;
    Return<void> registerDirectChannel(const SharedMemInfo& mem,
                                       registerDirectChannel_cb _hidl_cb) override;
    Return<Result> unregisterDirectChannel(int32_t channelHandle) override;
    Return<void> configDirectReport(int32_t sensorHandle, int32_t channelHandle, RateLevel rate,
                                    configDirectReport_cb _hidl_cb) override;

    // vendor.huawei.hardware.sensors@1.0::ISensors
    Return<int32_t> getCalibrateTimeout(int32_t sensor_type) override;
    Return<int32_t> getSelftestTimeout(int32_t sensor_type) override;
    Return<int32_t> setCalibrate(int32_t sensor_type, int32_t command) override;
    Return<int32_t> getCalibrateResult(int32_t sensor_type) override;
    Return<int32_t> setSelftest(int32_t sensor_type, int32_t command) override;
    Return<int32_t> getSelftestResult(int32_t sensor_type) override;
    Return<void> getCalibrateType(int32_t sensor_type, int32_t command,
                                  getCalibrateType_cb _hidl_cb) override;
    Return<int32_t> alsActivate(bool enabled) override;
    Return<int32_t> getAlsLuxValue() override;
    Return<int32_t> getAlsCalibrateThresholdFromMag() override;
    Return<int32_t> setCalibrateExtern(int32_t sensor_type, int32_t command,
                                       const hidl_vec<uint32_t>& data) override;
    Return<void> getCalibrateResultExtern(int32_t sensor_type,
                                          getCalibrateResultExtern_cb _hidl_cb) override;
    Return<int32_t> colorActivate(bool enabled) override;
    Return<void> getSensorData(int32_t sensor_type, getSensorData_cb _hidl_cb) override;
    Return<int32_t> setPsExternalIrMode(int32_t mode) override;
    Return<int32_t> getPsExternalIrMode() override;
    Return<bool> SupportSensorFeature(int32_t feature) override;
    Return<int32_t> sensorActivate(int32_t handle, bool enabled, int64_t period_ns) override;

  private:
    void onAlsLuxUpdate(int32_t lux);
    int32_t setCameraAlsLocked(bool enabled, int64_t periodNs);

    SensorHub hub_;
    std::mutex pollMutex_;

    // Shared ALS ownership between framework activate() and camera alsActivate()/sensorActivate().
    std::mutex alsOwnerMutex_;
    bool fwkAlsActive_ = false;
    bool camAlsActive_ = false;
    std::atomic<int32_t> cachedAlsLux_{-1};
};

}  // namespace android::hardware::sensors::V1_0::ppa
