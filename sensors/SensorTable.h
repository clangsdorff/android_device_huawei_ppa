/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#pragma once

#include <android/hardware/sensors/1.0/types.h>

#include <cstdint>
#include <string>

namespace android::hardware::sensors::V1_0::ppa {

enum SensorHandle : int32_t {
    kHandleAccelerometer = 0,
    kHandleMagneticField = 1,
    kHandleOrientation = 2,
    kHandleLight = 3,
    kHandleProximity = 4,
    kHandleGravity = 6,
    kHandleLinearAcceleration = 7,
    kHandleRotationVector = 8,
    kHandleHall = 11,
    kHandleMagneticFieldUncal = 12,
    kHandleSignificantMotion = 15,
    kHandleStepCounter = 17,
    kHandleGeomagRotationVector = 18,
    kHandleRpc = 24,
};

enum SensorHubType : uint16_t {
    kHubMetaData = 0,
    kHubAccelerometer = 1,
    kHubMagnetic = 3,
    kHubLight = 4,
    kHubProximity = 5,
    kHubLinearAccelerate = 7,
    kHubGravity = 8,
    kHubOrientation = 9,
    kHubRotateVector = 10,
    kHubHall = 16,
    kHubMagneticUncal = 17,
    kHubSignificantMotion = 20,
    kHubStepCounter = 22,
    kHubGeomagRotateVector = 23,
    kHubRpc = 29,
    kHubAdditionalInfo = 46,
};

struct SensorDescriptor {
    int32_t handle;
    uint16_t hubType;
    int32_t androidType;
    std::string name;
    std::string vendor;
    int32_t version;
    std::string typeAsString;
    std::string requiredPermission;
    float maxRange;
    float resolution;
    float power;
    int32_t minDelay;
    int32_t maxDelay;
    uint32_t fifoReservedEventCount;
    uint32_t fifoMaxEventCount;
    uint32_t flags;
    const char* sysfsInfoPath;
};

struct SensorTableEntry {
    int32_t handle;
    uint16_t hubType;
    int32_t androidType;
    const char* name;
    const char* vendor;
    int32_t version;
    const char* typeAsString;
    const char* requiredPermission;
    float maxRange;
    float resolution;
    float power;
    int32_t minDelay;
    int32_t maxDelay;
    uint32_t fifoReservedEventCount;
    uint32_t fifoMaxEventCount;
    uint32_t flags;
    const char* sysfsInfoPath;
};

constexpr SensorTableEntry kDefaultSensors[] = {
        {
                .handle = kHandleAccelerometer,
                .hubType = kHubAccelerometer,
                .androidType = 1,
                .name = "acc_s002_004",
                .vendor = "acc_s002",
                .version = 1,
                .typeAsString = "android.sensor.accelerometer",
                .requiredPermission = "",
                .maxRange = 78.4532f,
                .resolution = 0.009577f,
                .power = 0.23f,
                .minDelay = 5000,
                .maxDelay = 200000,
                // Keep FIFO 0 so framework never uses BATCH ioctl (20ms batched hub data is 1/4x).
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = "/sys/class/sensors/acc_sensor/acc_sensorlist_info",
        },
        {
                .handle = kHandleMagneticField,
                .hubType = kHubMagnetic,
                .androidType = 2,
                .name = "mag_s002_001",
                .vendor = "mag_s002",
                .version = 1,
                .typeAsString = "android.sensor.magnetic_field",
                .requiredPermission = "",
                .maxRange = 2000.0f,
                .resolution = 0.0625f,
                .power = 6.8f,
                .minDelay = 10000,
                .maxDelay = 200000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = "/sys/class/sensors/mag_sensor/mag_sensorlist_info",
        },
        {
                .handle = kHandleOrientation,
                .hubType = kHubOrientation,
                .androidType = 3,
                .name = "orientation",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.orientation",
                .requiredPermission = "",
                .maxRange = 360.0f,
                .resolution = 0.1f,
                .power = 13.0f,
                .minDelay = 10000,
                .maxDelay = 20000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleLight,
                .hubType = kHubLight,
                .androidType = 5,
                .name = "als_s003_004",
                .vendor = "als_s003",
                .version = 1,
                .typeAsString = "android.sensor.light",
                .requiredPermission = "",
                .maxRange = 10000.0f,
                .resolution = 1.0f,
                .power = 0.75f,
                .minDelay = 0,
                .maxDelay = 0,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x2,
                .sysfsInfoPath = "/sys/class/sensors/als_sensor/als_sensorlist_info",
        },
        {
                .handle = kHandleProximity,
                .hubType = kHubProximity,
                .androidType = 8,
                .name = "ps_s003_004",
                .vendor = "ps_s003",
                .version = 1,
                .typeAsString = "android.sensor.proximity",
                .requiredPermission = "",
                .maxRange = 5.0f,
                .resolution = 5.0f,
                .power = 0.75f,
                .minDelay = 0,
                .maxDelay = 200000,
                .fifoReservedEventCount = 100,
                .fifoMaxEventCount = 100,
                .flags = 0x3,
                .sysfsInfoPath = "/sys/class/sensors/ps_sensor/ps_sensorlist_info",
        },
        {
                .handle = kHandleGravity,
                .hubType = kHubGravity,
                .androidType = 9,
                .name = "gravity",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.gravity",
                .requiredPermission = "",
                .maxRange = 9.8067f,
                .resolution = 0.153281f,
                .power = 0.2f,
                .minDelay = 10000,
                .maxDelay = 20000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleLinearAcceleration,
                .hubType = kHubLinearAccelerate,
                .androidType = 10,
                .name = "linear Acceleration",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.linear_acceleration",
                .requiredPermission = "",
                .maxRange = 78.4532f,
                .resolution = 0.009577f,
                .power = 0.2f,
                .minDelay = 10000,
                .maxDelay = 20000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleRotationVector,
                .hubType = kHubRotateVector,
                .androidType = 11,
                .name = "rotation Vector",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.rotation_vector",
                .requiredPermission = "",
                .maxRange = 1.0f,
                .resolution = 0.0f,
                .power = 6.1f,
                .minDelay = 10000,
                .maxDelay = 20000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleHall,
                .hubType = kHubHall,
                .androidType = 65538,
                .name = "HALL sensor",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.hall",
                .requiredPermission = "",
                .maxRange = 1.0f,
                .resolution = 1.0f,
                .power = 0.75f,
                .minDelay = 0,
                .maxDelay = 0,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x2,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleMagneticFieldUncal,
                .hubType = kHubMagneticUncal,
                .androidType = 14,
                .name = "uncalibrated Magnetic Field",
                .vendor = "Asahi Kasei Microdevices",
                .version = 1,
                .typeAsString = "android.sensor.magnetic_field_uncalibrated",
                .requiredPermission = "",
                .maxRange = 2000.0f,
                .resolution = 0.0625f,
                .power = 6.8f,
                .minDelay = 16667,
                .maxDelay = 200000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleSignificantMotion,
                .hubType = kHubSignificantMotion,
                .androidType = 17,
                .name = "significant Motion",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.significant_motion",
                .requiredPermission = "",
                .maxRange = 2147483648.0f,
                .resolution = 1.0f,
                .power = 0.23f,
                .minDelay = -1,
                .maxDelay = 0,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x5,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleStepCounter,
                .hubType = kHubStepCounter,
                .androidType = 19,
                .name = "step counter",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.step_counter",
                .requiredPermission = "",
                .maxRange = 2147483648.0f,
                .resolution = 1.0f,
                .power = 0.23f,
                .minDelay = 0,
                .maxDelay = 0,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x2,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleGeomagRotationVector,
                .hubType = kHubGeomagRotateVector,
                .androidType = 20,
                .name = "geomagnetic Rotation Vector",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.geomagnetic_rotation_vector",
                .requiredPermission = "",
                .maxRange = 1.0f,
                .resolution = 0.0f,
                .power = 6.1f,
                .minDelay = 10000,
                .maxDelay = 200000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x0,
                .sysfsInfoPath = nullptr,
        },
        {
                .handle = kHandleRpc,
                .hubType = kHubRpc,
                .androidType = 65552,
                .name = "RPC sensor",
                .vendor = "huawei",
                .version = 1,
                .typeAsString = "android.sensor.rpc",
                .requiredPermission = "",
                .maxRange = 65535.0f,
                .resolution = 1.0f,
                .power = 5.0f,
                .minDelay = 500000,
                .maxDelay = 1000000,
                .fifoReservedEventCount = 0,
                .fifoMaxEventCount = 0,
                .flags = 0x2,
                .sysfsInfoPath = nullptr,
        },
};

}  // namespace android::hardware::sensors::V1_0::ppa
