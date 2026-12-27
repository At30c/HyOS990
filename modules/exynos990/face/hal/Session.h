/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990 face HAL: the AIDL session (android.hardware.biometrics.face V4) over the Samsung engine.
 */
#pragma once

#include <aidl/android/hardware/biometrics/face/BnSession.h>
#include <aidl/android/hardware/biometrics/face/ISessionCallback.h>

#include <chrono>
#include <deque>
#include <mutex>
#include <vector>

#include "Preview.h"

namespace aidl::android::hardware::biometrics::face {

using ::aidl::android::hardware::biometrics::common::ICancellationSignal;
using ::aidl::android::hardware::biometrics::common::OperationContext;
using ::aidl::android::hardware::common::NativeHandle;
using ::aidl::android::hardware::keymaster::HardwareAuthToken;

class Session : public BnSession {
  public:
    Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb);
    ~Session() override;

    ndk::ScopedAStatus generateChallenge() override;
    ndk::ScopedAStatus revokeChallenge(int64_t challenge) override;
    ndk::ScopedAStatus getEnrollmentConfig(EnrollmentType enrollmentType,
                                           std::vector<EnrollmentStageConfig>* _aidl_return) override;
    ndk::ScopedAStatus enroll(const HardwareAuthToken& hat, EnrollmentType enrollmentType,
                              const std::vector<Feature>& features, const std::optional<NativeHandle>& previewSurface,
                              std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus authenticate(int64_t operationId, std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus detectInteraction(std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus enumerateEnrollments() override;
    ndk::ScopedAStatus removeEnrollments(const std::vector<int32_t>& enrollmentIds) override;
    ndk::ScopedAStatus getFeatures() override;
    ndk::ScopedAStatus setFeature(const HardwareAuthToken& hat, Feature feature, bool enabled) override;
    ndk::ScopedAStatus getAuthenticatorId() override;
    ndk::ScopedAStatus invalidateAuthenticatorId() override;
    ndk::ScopedAStatus resetLockout(const HardwareAuthToken& hat) override;
    ndk::ScopedAStatus close() override;
    ndk::ScopedAStatus authenticateWithContext(int64_t operationId, const OperationContext& context,
                                               std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus enrollWithContext(const HardwareAuthToken& hat, EnrollmentType enrollmentType,
                                         const std::vector<Feature>& features,
                                         const std::optional<NativeHandle>& previewSurface,
                                         const OperationContext& context,
                                         std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus detectInteractionWithContext(const OperationContext& context,
                                                    std::shared_ptr<ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus onContextChanged(const OperationContext& context) override;
    ndk::ScopedAStatus enrollWithOptions(const FaceEnrollOptions& options,
                                         std::shared_ptr<ICancellationSignal>* _aidl_return) override;

    // Cancels the running enrollment or authentication (ICancellationSignal).
    ndk::ScopedAStatus cancel();

    // Samsung engine events (Engine's callback, engine threads).
    void onEnrollResult(uint32_t faceId, uint32_t remaining);
    void onAuthenticated(uint32_t faceId, const std::vector<uint8_t>& token);
    void onAcquired(int32_t acquiredInfo, int32_t vendorCode);
    void onError(int32_t error, int32_t vendorCode);
    void onRemoved(const std::vector<uint32_t>& removed);
    void onEnumerate(const std::vector<uint32_t>& faceIds);
    void onLockoutChanged(uint64_t durationMillis);
    void onPreview(const uint8_t* data, size_t size, int32_t width, int32_t height, int32_t format,
                   uint32_t orientation);

  private:
    enum class Operation { NONE, ENROLL, AUTHENTICATE, REMOVE };

    ndk::ScopedAStatus startEnroll(const HardwareAuthToken& hat, const std::vector<Feature>& features,
                                   ANativeWindow* window, std::shared_ptr<ICancellationSignal>* _aidl_return);
    ndk::ScopedAStatus startAuthenticate(int64_t operationId, std::shared_ptr<ICancellationSignal>* _aidl_return);
    void removeNext();
    void finish();

    const int32_t mSensorId;
    const int32_t mUserId;
    const std::shared_ptr<ISessionCallback> mCb;
    Preview mPreview;

    std::mutex mLock;
    Operation mOperation = Operation::NONE;
    int mStepsSent = 0;  // Xiaomi ring steps (vendor code 19) sent in this enrollment
    std::chrono::steady_clock::time_point mInsufficientSince{};  // start of a run of INSUFFICIENT frames
    int64_t mOperationId = 0;
    std::deque<uint32_t> mRemoveQueue;
    std::vector<int32_t> mRemoved;
};

}  // namespace aidl::android::hardware::biometrics::face
