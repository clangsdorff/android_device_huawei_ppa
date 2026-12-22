/*
 * SPDX-FileCopyrightText: 2026 Langsdorff
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "android.hardware.biometrics.fingerprint-service.ppa"

#include "Fingerprint.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <cstdlib>
#include <string>

using aidl::android::hardware::biometrics::fingerprint::Fingerprint;

int main(int /*argc*/, char** argv) {
    android::base::InitLogging(argv);
    LOG(INFO) << "Silead GSL6157B Fingerprint AIDL V5 HAL starting";

    ABinderProcess_setThreadPoolMaxThreadCount(2);
    ABinderProcess_startThreadPool();

    auto hal = ndk::SharedRefBase::make<Fingerprint>();
    if (!hal->isReady()) {
        LOG(ERROR) << "Fingerprint hardware initialization failed";
        return EXIT_FAILURE;
    }

    const std::string instance = std::string(Fingerprint::descriptor) + "/default";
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
