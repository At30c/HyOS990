/*
 * Copyright (C) 2024 The LineageOS Project
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "Fingerprint.h"
#include "XiaomiFingerprint.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using ::aidl::android::hardware::biometrics::fingerprint::Fingerprint;
using ::aidl::vendor::xiaomi::hardware::fingerprintextension::XiaomiFingerprint;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    std::shared_ptr<Fingerprint> fingerprint = ndk::SharedRefBase::make<Fingerprint>();

    const std::string instance = std::string() + Fingerprint::descriptor + "/default";
    binder_status_t status =
            AServiceManager_addService(fingerprint->asBinder().get(), instance.c_str());
    CHECK(status == STATUS_OK);

    // HyOS990: the Xiaomi extension HyperOS looks up next to IFingerprint. Not fatal: the
    // fingerprint keeps working without it.
    std::shared_ptr<XiaomiFingerprint> extension = ndk::SharedRefBase::make<XiaomiFingerprint>();
    const std::string extInstance = std::string() + XiaomiFingerprint::descriptor + "/default";
    if (AServiceManager_addService(extension->asBinder().get(), extInstance.c_str()) != STATUS_OK)
        LOG(ERROR) << "Could not register " << extInstance;

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not reach
}
