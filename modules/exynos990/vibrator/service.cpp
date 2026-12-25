/*
 * Copyright (C) 2021 The LineageOS Project
 * Copyright (C) 2026 HyOS990 (At30c)
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include "Vibrator.h"
#include "VibratorExt.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using ::aidl::android::hardware::vibrator::Vibrator;
using ::aidl::vendor::hardware::vibratorfeature::VibratorExt;

// HyOS990: an optional argument replaces /vendor/etc/hyos_haptics.conf (calibration runs).
// The Xiaomi IVibratorExt (VibratorExt.h) is the extension of the IVibrator binder, which is also
// registered as IVibrator/vibratorfeature: HyperOS's VibratorManagerServiceImpl looks for that
// instance when ro.vendor.api_level is below 202504 (29 on the S20 family) and asks it for the
// extension; the AOSP vibrator service keeps using IVibrator/default (the same binder).
int main(int argc, char** argv) {
    ABinderProcess_setThreadPoolMaxThreadCount(0);
    std::shared_ptr<Vibrator> vibrator = argc > 1 ? ndk::SharedRefBase::make<Vibrator>(argv[1])
                                                        : ndk::SharedRefBase::make<Vibrator>();
    std::shared_ptr<VibratorExt> extension = ndk::SharedRefBase::make<VibratorExt>(vibrator);
    std::weak_ptr<VibratorExt> weak = extension;
    vibrator->setExtStop([weak] {
        if (auto ext = weak.lock()) ext->stopPlayback();
    });
    ndk::SpAIBinder binder = vibrator->asBinder();
    CHECK(AIBinder_setExtension(binder.get(), extension->asBinder().get()) == STATUS_OK);

    const std::string name = std::string() + Vibrator::descriptor + "/default";
    CHECK(AServiceManager_addService(binder.get(), name.c_str()) == STATUS_OK) << name;
    // Not fatal: without its VINTF declaration (an older manifest) only the extension is missing.
    const std::string feature = std::string() + Vibrator::descriptor + "/vibratorfeature";
    if (AServiceManager_addService(binder.get(), feature.c_str()) != STATUS_OK)
        LOG(ERROR) << "could not register " << feature << "; HyperOS will not find IVibratorExt";

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // should not reach
}
