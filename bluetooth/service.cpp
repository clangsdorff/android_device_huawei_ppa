/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.bluetooth-service.ppa"

#include "BluetoothHci.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <cstdlib>
#include <string>

using aidl::android::hardware::bluetooth::ppa::BluetoothHci;

int main(int /*argc*/, char** argv) {
    android::base::InitLogging(argv);

    ABinderProcess_setThreadPoolMaxThreadCount(0);

    auto hal = ndk::SharedRefBase::make<BluetoothHci>();
    const std::string instance = std::string(BluetoothHci::descriptor) + "/default";
    const binder_status_t status =
            AServiceManager_addService(hal->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        LOG(ERROR) << "AServiceManager_addService failed for " << instance
                   << ", status=" << status;
        return EXIT_FAILURE;
    }

    LOG(INFO) << "Registered " << instance;
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
