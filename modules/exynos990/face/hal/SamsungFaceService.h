/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990: the public methods of android::FaceService, the engine class of the Samsung face HAL
 * (vendor/lib64/libFaceService.so, F415F and G986B firmwares). The Samsung HIDL service is a thin wrapper that
 * takes FaceService::getPointer (creates the singleton and runs FaceService::init) and calls these methods; this
 * HAL does the same in process. Declared only for the mangled names of the exported symbols (nm -D -C of the
 * library); the class is never constructed or derived here, so its layout does not matter. Every method takes
 * FaceService's own lock; results come back through the callback given to setNotifyCallback.
 */
#pragma once

#include <cstdint>
#include <vector>

#include <android/hardware/biometrics/face/1.0/types.h>
#include <hardware/hw_auth_token.h>
#include <utils/StrongPointer.h>
#include <vendor/samsung/hardware/biometrics/face/2.0/ISehBiometricsFaceClientCallback.h>

namespace android {

class IFaceService;

class FaceService {
  public:
    using Callback = ::vendor::samsung::hardware::biometrics::face::V2_0::ISehBiometricsFaceClientCallback;
    using Feature = ::android::hardware::biometrics::face::V1_0::Feature;

    // The singleton, created on the first call; the IFaceService interface sits at offset 0 of the object.
    static int getPointer(IFaceService** service);

    int setNotifyCallback(const sp<Callback>& callback, uint64_t& deviceId);
    int clearNotifyCallback();
    int setActiveUser(uint32_t userId, const char* storePath);
    int generateChallenge(uint32_t timeoutSec, uint64_t& challenge);
    int revokeChallenge();
    int enroll(const hw_auth_token_t* hat, uint32_t timeoutSec, std::vector<Feature>& features);
    // The Samsung HIDL service passes type 2 and no data for IBiometricsFace::authenticate.
    int authenticate(uint64_t operationId, uint32_t type, const std::vector<uint8_t>& data);
    int cancel();
    int enumerate();
    int remove(uint32_t faceId);
    int resetLockout(const hw_auth_token_t* hat);
    int getAuthenticatorId(uint64_t& authenticatorId);
    int userActivity();

    FaceService() = delete;
    FaceService(const FaceService&) = delete;
};

}  // namespace android
