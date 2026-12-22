/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.sensors@1.0-service.ppa"

#include "Sensors.h"

#include <android-base/logging.h>
#include <hidl/HidlTransportSupport.h>
#include <unistd.h>

#include <cstdlib>

using android::sp;
using android::status_t;
using android::hardware::configureRpcThreadpool;
using android::hardware::joinRpcThreadpool;
using android::hardware::sensors::V1_0::ppa::Sensors;

int main(int /*argc*/, char** argv) {
    android::base::InitLogging(argv);

    configureRpcThreadpool(4, true /* callerWillJoin */);

    sp<Sensors> sensors = new Sensors();
    if (!sensors->init()) {
        LOG(ERROR) << "Failed to initialize SensorHub";
        return EXIT_FAILURE;
    }

    status_t status = sensors->registerAsService("default");
    if (status != android::OK) {
        LOG(ERROR) << "Failed to register ISensors/default, status=" << status;
        // The reader threads block in read() and cannot be joined.
        _exit(EXIT_FAILURE);
    }

    LOG(INFO) << "Registered vendor.huawei.hardware.sensors@1.0::ISensors/default";
    joinRpcThreadpool();
    return EXIT_FAILURE;
}
