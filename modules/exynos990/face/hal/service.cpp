/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990 face HAL: android.hardware.biometrics.face.IFace/default (AIDL V4) over the Samsung face engine.
 */
#define LOG_TAG "HyosFace"

#include "Engine.h"
#include "Face.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <hidl/HidlTransportSupport.h>

#include <thread>

using ::aidl::android::hardware::biometrics::face::Engine;
using ::aidl::android::hardware::biometrics::face::Face;

int main() {
    // The engine reaches cameraserver through the HIDL camera service (libcamera2ndk_vendor), whose device
    // callbacks need hwbinder threads in this process.
    ::android::hardware::configureRpcThreadpool(2, true /* callerWillJoin */);
    std::thread([] { ::android::hardware::joinRpcThreadpool(); }).detach();

    Engine::get().init();

    ABinderProcess_setThreadPoolMaxThreadCount(2);
    std::shared_ptr<Face> face = ndk::SharedRefBase::make<Face>();
    const std::string instance = std::string() + Face::descriptor + "/default";
    binder_status_t status = AServiceManager_addService(face->asBinder().get(), instance.c_str());
    CHECK(status == STATUS_OK) << "Cannot register " << instance;
    LOG(INFO) << "Registered " << instance;

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
