/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define LOG_TAG "HyosFace"

#include "Face.h"

#include "Engine.h"
#include "Session.h"

#include <android-base/logging.h>
#include <android-base/properties.h>

namespace aidl::android::hardware::biometrics::face {

namespace {

// The face sensor id the HIDL configuration used (config_biometric_sensors 1:8:255); the fingerprint is 0.
constexpr int32_t kSensorId = 1;
// HyperOS's enrollment screen sizes its preview buffer 640x480, the size of the trusted app's preview frames.
constexpr int32_t kPreviewWidth = 640;
constexpr int32_t kPreviewHeight = 480;

}  // namespace

ndk::ScopedAStatus Face::getSensorProps(std::vector<SensorProps>* _aidl_return) {
    common::ComponentInfo hal;
    hal.componentId = "faceSensor";
    hal.hardwareVersion = "Samsung SEC_FR (TEEGRIS)";
    hal.firmwareVersion = ::android::base::GetProperty("ro.vendor.build.version.incremental", "");
    hal.softwareVersion = "HyOS990 face HAL 1";

    SensorProps props;
    props.commonProps.sensorId = kSensorId;
    // Samsung's face recognition was a weak biometric (screen unlock, not payments or keys).
    props.commonProps.sensorStrength = common::SensorStrength::WEAK;
    props.commonProps.maxEnrollmentsPerUser = 1;
    props.commonProps.componentInfo = {hal};
    props.sensorType = FaceSensorType::RGB;
    props.halControlsPreview = true;
    props.enrollPreviewWidth = kPreviewWidth;
    props.enrollPreviewHeight = kPreviewHeight;
    props.supportsDetectInteraction = false;
    *_aidl_return = {props};
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Face::createSession(int32_t sensorId, int32_t userId, const std::shared_ptr<ISessionCallback>& cb,
                                       std::shared_ptr<ISession>* _aidl_return) {
    auto session = ndk::SharedRefBase::make<Session>(sensorId, userId, cb);
    Engine::get().attach(session);
    *_aidl_return = session;
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::biometrics::face
