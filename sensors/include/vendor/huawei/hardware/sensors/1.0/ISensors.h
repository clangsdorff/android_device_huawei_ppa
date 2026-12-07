/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef VENDOR_HUAWEI_HARDWARE_SENSORS_V1_0_ISENSORS_H
#define VENDOR_HUAWEI_HARDWARE_SENSORS_V1_0_ISENSORS_H

#include <android/hardware/sensors/1.0/ISensors.h>
#include <hidl/HidlSupport.h>
#include <hidl/MQDescriptor.h>
#include <hidl/Status.h>
#include <utils/NativeHandle.h>
#include <utils/misc.h>

#include <cstdint>
#include <functional>
#include <string>

namespace vendor {
namespace huawei {
namespace hardware {
namespace sensors {
namespace V1_0 {

/*
 * ABI-compatible declaration for prebuilt vendor.huawei.hardware.sensors@1.0.so.
 * Virtual method order (slots 23..40) matches BnHwSensors::_hidl_* dispatch offsets.
 */
struct ISensors : public ::android::hardware::sensors::V1_0::ISensors {
    typedef ISensors pure;

    static const char* descriptor;

    using getCalibrateType_cb =
            std::function<void(int32_t ret, const ::android::hardware::hidl_string& type)>;
    using getCalibrateResultExtern_cb = std::function<void(
            int32_t ret,
            const ::android::hardware::hidl_vec<uint32_t>& data1,
            const ::android::hardware::hidl_vec<uint32_t>& data2,
            const ::android::hardware::hidl_vec<uint32_t>& data3,
            const ::android::hardware::hidl_vec<uint32_t>& data4)>;
    using getSensorData_cb =
            std::function<void(int32_t ret, const ::android::hardware::hidl_vec<int32_t>& data)>;

    virtual ::android::hardware::Return<int32_t> getCalibrateTimeout(int32_t sensor_type) = 0;
    virtual ::android::hardware::Return<int32_t> getSelftestTimeout(int32_t sensor_type) = 0;
    virtual ::android::hardware::Return<int32_t> setCalibrate(int32_t sensor_type,
                                                              int32_t command) = 0;
    virtual ::android::hardware::Return<int32_t> getCalibrateResult(int32_t sensor_type) = 0;
    virtual ::android::hardware::Return<int32_t> setSelftest(int32_t sensor_type,
                                                             int32_t command) = 0;
    virtual ::android::hardware::Return<int32_t> getSelftestResult(int32_t sensor_type) = 0;
    virtual ::android::hardware::Return<void> getCalibrateType(
            int32_t sensor_type, int32_t command, getCalibrateType_cb _hidl_cb) = 0;
    virtual ::android::hardware::Return<int32_t> alsActivate(bool enabled) = 0;
    virtual ::android::hardware::Return<int32_t> getAlsLuxValue() = 0;
    virtual ::android::hardware::Return<int32_t> getAlsCalibrateThresholdFromMag() = 0;
    virtual ::android::hardware::Return<int32_t> setCalibrateExtern(
            int32_t sensor_type, int32_t command,
            const ::android::hardware::hidl_vec<uint32_t>& data) = 0;
    virtual ::android::hardware::Return<void> getCalibrateResultExtern(
            int32_t sensor_type, getCalibrateResultExtern_cb _hidl_cb) = 0;
    virtual ::android::hardware::Return<int32_t> colorActivate(bool enabled) = 0;
    virtual ::android::hardware::Return<void> getSensorData(int32_t sensor_type,
                                                            getSensorData_cb _hidl_cb) = 0;
    virtual ::android::hardware::Return<int32_t> setPsExternalIrMode(int32_t mode) = 0;
    virtual ::android::hardware::Return<int32_t> getPsExternalIrMode() = 0;
    virtual ::android::hardware::Return<bool> SupportSensorFeature(int32_t feature) = 0;
    virtual ::android::hardware::Return<int32_t> sensorActivate(int32_t handle, bool enabled,
                                                                int64_t period_ns) = 0;

    ::android::hardware::Return<void> interfaceChain(interfaceChain_cb _hidl_cb) override;
    ::android::hardware::Return<void> debug(
            const ::android::hardware::hidl_handle& fd,
            const ::android::hardware::hidl_vec<::android::hardware::hidl_string>& options) override;
    ::android::hardware::Return<void> interfaceDescriptor(
            interfaceDescriptor_cb _hidl_cb) override;
    ::android::hardware::Return<void> getHashChain(getHashChain_cb _hidl_cb) override;
    ::android::hardware::Return<void> setHALInstrumentation() override;
    ::android::hardware::Return<bool> linkToDeath(
            const ::android::sp<::android::hardware::hidl_death_recipient>& recipient,
            uint64_t cookie) override;
    ::android::hardware::Return<void> ping() override;
    ::android::hardware::Return<void> getDebugInfo(getDebugInfo_cb _hidl_cb) override;
    ::android::hardware::Return<void> notifySyspropsChanged() override;
    ::android::hardware::Return<bool> unlinkToDeath(
            const ::android::sp<::android::hardware::hidl_death_recipient>& recipient) override;

    static ::android::hardware::Return<::android::sp<ISensors>> castFrom(
            const ::android::sp<ISensors>& parent, bool emitError = false);
    static ::android::hardware::Return<::android::sp<ISensors>> castFrom(
            const ::android::sp<::android::hardware::sensors::V1_0::ISensors>& parent,
            bool emitError = false);
    static ::android::hardware::Return<::android::sp<ISensors>> castFrom(
            const ::android::sp<::android::hidl::base::V1_0::IBase>& parent,
            bool emitError = false);

    static ::android::sp<ISensors> tryGetService(const std::string& serviceName = "default",
                                                 bool getStub = false);
    static ::android::sp<ISensors> getService(const std::string& serviceName = "default",
                                              bool getStub = false);
    ::android::status_t registerAsService(const std::string& serviceName = "default");
    static bool registerForNotifications(
            const std::string& serviceName,
            const ::android::sp<::android::hidl::manager::V1_0::IServiceNotification>& notification);
};

}  // namespace V1_0
}  // namespace sensors
}  // namespace hardware
}  // namespace huawei
}  // namespace vendor

#endif  // VENDOR_HUAWEI_HARDWARE_SENSORS_V1_0_ISENSORS_H
