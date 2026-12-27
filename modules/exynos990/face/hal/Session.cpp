/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define LOG_TAG "HyosFaceSession"

#include "Session.h"

#include "Engine.h"

#include <aidl/android/hardware/biometrics/common/BnCancellationSignal.h>
#include <android-base/logging.h>
#include <android-base/properties.h>

#include <endian.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <string>

namespace aidl::android::hardware::biometrics::face {

namespace {

using LegacyFeature = ::android::hardware::biometrics::face::V1_0::Feature;

// The values the framework's HIDL face path used (Face10 / HidlToAidlSessionAdapter).
constexpr uint32_t kChallengeTimeoutSec = 600;
constexpr uint32_t kEnrollTimeoutSec = 75;
// What the Samsung HIDL service passes to FaceService::authenticate for IBiometricsFace::authenticate.
constexpr uint32_t kAuthenticateType = 2;
// HyperOS enrollment screen: "face in the frame" (a vendor acquired code of Xiaomi's HAL). It moves the screen
// from "position your face" to its input step and starts the progress ring.
constexpr int32_t kMiFaceInFrame = 19;

// HyperOS Settings draws the enrollment ring in FACE_INPUT_MULTI_STEP segments (5, or 9 with
// persist.vendor.miface.info.enroll_version other than 1): each vendor code 19 adds one (the first also ends the
// "face detected" animation) and the enrollment progress fills the rest and shows the success screen.
int ringSteps() {
    return ::android::base::GetIntProperty("persist.vendor.miface.info.enroll_version", 1) == 1 ? 5 : 9;
}
// HIDL FaceError values without an AIDL Error (android.hardware.biometrics.face@1.0 types.hal).
constexpr int32_t kLegacyLockout = 7;
constexpr int32_t kLegacyLockoutPermanent = 9;
constexpr int64_t kLockoutMillis = 30000;

// AIDL token to the keymaster layout the engine takes; type and timestamp in network order. Same conversion as
// the LineageOS Samsung fingerprint HAL (Legacy2Aidl.h, Apache-2.0).
void toLegacy(const HardwareAuthToken& token, hw_auth_token_t& hat) {
    hat = {};
    hat.version = HW_AUTH_TOKEN_VERSION;
    hat.challenge = token.challenge;
    hat.user_id = token.userId;
    hat.authenticator_id = token.authenticatorId;
    hat.authenticator_type = htobe32(static_cast<uint32_t>(token.authenticatorType));
    hat.timestamp = htobe64(token.timestamp.milliSeconds);
    std::copy_n(token.mac.begin(), std::min(token.mac.size(), sizeof(hat.hmac)), hat.hmac);
}

// The engine's token (hw_auth_token_t bytes), or none for operation 0 (keyguard): the sensor is weak, so the
// token never reaches keystore, but the framework expects one with a MAC.
HardwareAuthToken fromLegacy(const std::vector<uint8_t>& bytes, int64_t operationId) {
    HardwareAuthToken token;
    if (bytes.size() >= sizeof(hw_auth_token_t)) {
        hw_auth_token_t hat;
        std::copy_n(bytes.begin(), sizeof(hat), reinterpret_cast<uint8_t*>(&hat));
        token.challenge = hat.challenge;
        token.userId = hat.user_id;
        token.authenticatorId = hat.authenticator_id;
        token.authenticatorType =
                static_cast<keymaster::HardwareAuthenticatorType>(be32toh(hat.authenticator_type));
        token.timestamp.milliSeconds = be64toh(hat.timestamp);
        token.mac.assign(std::begin(hat.hmac), std::end(hat.hmac));
    } else {
        token.challenge = operationId;
        token.mac.assign(32, 0);
    }
    return token;
}

Error toError(int32_t legacy) {
    switch (legacy) {
        case 1: return Error::HW_UNAVAILABLE;
        case 2: return Error::UNABLE_TO_PROCESS;
        case 3: return Error::TIMEOUT;
        case 4: return Error::NO_SPACE;
        case 5: return Error::CANCELED;
        case 6: return Error::UNABLE_TO_REMOVE;
        case 8: return Error::VENDOR;
        default: return Error::UNKNOWN;
    }
}

// HIDL FaceAcquiredInfo GOOD (0) .. VENDOR (22) are AIDL AcquiredInfo GOOD (1) .. VENDOR (23).
AcquiredInfo toAcquiredInfo(int32_t legacy) {
    if (legacy < 0 || legacy > 22) return AcquiredInfo::VENDOR;
    return static_cast<AcquiredInfo>(legacy + 1);
}

// The engine's per-frame statuses, as libFaceService (FaceRecognizer::convertAcquireEvent) turns them into acquired
// codes. Its face positions follow what HyperOS Settings expects (1009 TOO_LEFT "move to the right", 1011 TOO_RIGHT,
// 1007 TOO_HIGH, 1013 TOO_LOW "lower your phone"), and the vendor codes it keeps (1006/1008/1010/1012/1014, 1005,
// 1017) fall to Settings' "keep your face inside the frame", so those pass unchanged. Two need translating:
// - INSUFFICIENT while authenticating is the engine's "no match in this frame" (it reports the rejection itself after
//   five), which HyperOS would show as "couldn't see your face clearly";
// - vendor 1015 is the engine's TOO_DARK while authenticating.
// While enrolling, the engine also sends INSUFFICIENT in short runs on frames it is still settling on (about a second
// before it takes the face, and before the last sample): only a run longer than kInsufficientHold reaches HyperOS.
constexpr int32_t kLegacyInsufficient = 1;  // FaceAcquiredInfo::INSUFFICIENT
constexpr int32_t kLegacyTooDark = 3;       // FaceAcquiredInfo::TOO_DARK
constexpr int32_t kSamsungAuthTooDark = 1015;
constexpr std::chrono::milliseconds kInsufficientHold{2000};

std::string storePath(int32_t userId) {
    return "/data/vendor_de/" + std::to_string(userId) + "/facedata";
}

class CancellationSignal : public common::BnCancellationSignal {
  public:
    explicit CancellationSignal(std::weak_ptr<Session> session) : mSession(std::move(session)) {}
    ndk::ScopedAStatus cancel() override {
        if (auto session = mSession.lock()) return session->cancel();
        return ndk::ScopedAStatus::ok();
    }

  private:
    std::weak_ptr<Session> mSession;
};

}  // namespace

Session::Session(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb)
    : mSensorId(sensorId), mUserId(userId), mCb(std::move(cb)) {
    Engine& engine = Engine::get();
    if (!engine.init()) return;
    // The framework's HIDL face path created this directory; with an AIDL HAL nobody does.
    const std::string path = storePath(userId);
    if (mkdir(path.c_str(), 0700) != 0 && errno != EEXIST) PLOG(WARNING) << "Cannot create " << path;
    std::lock_guard<std::mutex> lock(engine.callLock());
    int status = engine.service()->setActiveUser(static_cast<uint32_t>(userId), path.c_str());
    LOG(INFO) << "Session for user " << userId << " (sensor " << sensorId << "), setActiveUser " << status;
}

Session::~Session() {
    Engine::get().detach(this);
}

ndk::ScopedAStatus Session::generateChallenge() {
    auto* engine = Engine::get().service();
    uint64_t challenge = 0;
    if (engine != nullptr) {
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->generateChallenge(kChallengeTimeoutSec, challenge);
    }
    if (challenge == 0) {
        LOG(ERROR) << "generateChallenge failed";
        mCb->onError(Error::UNABLE_TO_PROCESS, 0);
    } else {
        mCb->onChallengeGenerated(static_cast<int64_t>(challenge));
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::revokeChallenge(int64_t challenge) {
    if (auto* engine = Engine::get().service()) {
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->revokeChallenge();
    }
    mCb->onChallengeRevoked(challenge);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::getEnrollmentConfig(EnrollmentType, std::vector<EnrollmentStageConfig>* _aidl_return) {
    _aidl_return->clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::startEnroll(const HardwareAuthToken& hat, const std::vector<Feature>& features,
                                        ANativeWindow* window, std::shared_ptr<ICancellationSignal>* _aidl_return) {
    *_aidl_return = ndk::SharedRefBase::make<CancellationSignal>(ref<Session>());
    auto* engine = Engine::get().service();
    if (engine == nullptr) {
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return ndk::ScopedAStatus::ok();
    }
    hw_auth_token_t legacyHat;
    toLegacy(hat, legacyHat);
    std::vector<LegacyFeature> legacyFeatures;
    for (Feature feature : features) {
        if (feature == Feature::REQUIRE_ATTENTION) legacyFeatures.push_back(LegacyFeature::REQUIRE_ATTENTION);
        if (feature == Feature::REQUIRE_DIVERSE_POSES) legacyFeatures.push_back(LegacyFeature::REQUIRE_DIVERSITY);
    }
    mPreview.setWindow(window);
    {
        std::lock_guard<std::mutex> lock(mLock);
        mOperation = Operation::ENROLL;
        mStepsSent = 0;
        mInsufficientSince = {};
    }
    std::lock_guard<std::mutex> lock(Engine::get().callLock());
    int status = engine->enroll(&legacyHat, kEnrollTimeoutSec, legacyFeatures);
    LOG(INFO) << "enroll " << status << (window != nullptr ? " with preview" : " without preview");
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enroll(const HardwareAuthToken& hat, EnrollmentType, const std::vector<Feature>& features,
                                   const std::optional<NativeHandle>&,
                                   std::shared_ptr<ICancellationSignal>* _aidl_return) {
    return startEnroll(hat, features, nullptr, _aidl_return);
}

ndk::ScopedAStatus Session::enrollWithContext(const HardwareAuthToken& hat, EnrollmentType,
                                              const std::vector<Feature>& features,
                                              const std::optional<NativeHandle>&, const OperationContext&,
                                              std::shared_ptr<ICancellationSignal>* _aidl_return) {
    return startEnroll(hat, features, nullptr, _aidl_return);
}

ndk::ScopedAStatus Session::enrollWithOptions(const FaceEnrollOptions& options,
                                              std::shared_ptr<ICancellationSignal>* _aidl_return) {
    ANativeWindow* window = options.surfacePreview.has_value() ? options.surfacePreview->get() : nullptr;
    return startEnroll(options.hardwareAuthToken, options.features, window, _aidl_return);
}

ndk::ScopedAStatus Session::startAuthenticate(int64_t operationId, std::shared_ptr<ICancellationSignal>* _aidl_return) {
    *_aidl_return = ndk::SharedRefBase::make<CancellationSignal>(ref<Session>());
    auto* engine = Engine::get().service();
    if (engine == nullptr) {
        mCb->onError(Error::HW_UNAVAILABLE, 0);
        return ndk::ScopedAStatus::ok();
    }
    {
        std::lock_guard<std::mutex> lock(mLock);
        mOperation = Operation::AUTHENTICATE;
        mOperationId = operationId;
    }
    std::lock_guard<std::mutex> lock(Engine::get().callLock());
    int status = engine->authenticate(static_cast<uint64_t>(operationId), kAuthenticateType, {});
    LOG(INFO) << "authenticate " << status;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::authenticate(int64_t operationId, std::shared_ptr<ICancellationSignal>* _aidl_return) {
    return startAuthenticate(operationId, _aidl_return);
}

ndk::ScopedAStatus Session::authenticateWithContext(int64_t operationId, const OperationContext&,
                                                    std::shared_ptr<ICancellationSignal>* _aidl_return) {
    return startAuthenticate(operationId, _aidl_return);
}

ndk::ScopedAStatus Session::detectInteraction(std::shared_ptr<ICancellationSignal>* _aidl_return) {
    *_aidl_return = ndk::SharedRefBase::make<CancellationSignal>(ref<Session>());
    mCb->onError(Error::UNABLE_TO_PROCESS, 0);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::detectInteractionWithContext(const OperationContext&,
                                                         std::shared_ptr<ICancellationSignal>* _aidl_return) {
    return detectInteraction(_aidl_return);
}

ndk::ScopedAStatus Session::cancel() {
    if (auto* engine = Engine::get().service()) {
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->cancel();
    }
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::enumerateEnrollments() {
    auto* engine = Engine::get().service();
    if (engine == nullptr) {
        mCb->onEnrollmentsEnumerated({});
        return ndk::ScopedAStatus::ok();
    }
    std::lock_guard<std::mutex> lock(Engine::get().callLock());
    engine->enumerate();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::removeEnrollments(const std::vector<int32_t>& enrollmentIds) {
    {
        std::lock_guard<std::mutex> lock(mLock);
        mOperation = Operation::REMOVE;
        mRemoveQueue.assign(enrollmentIds.begin(), enrollmentIds.end());
        mRemoved.clear();
    }
    removeNext();
    return ndk::ScopedAStatus::ok();
}

// One face at a time: the engine reports each removal on its own; the framework gets the whole list at the end.
void Session::removeNext() {
    uint32_t faceId;
    std::vector<int32_t> removed;
    bool done = false;
    {
        std::lock_guard<std::mutex> lock(mLock);
        if (mRemoveQueue.empty()) {
            removed.swap(mRemoved);
            mOperation = Operation::NONE;
            done = true;
        } else {
            faceId = mRemoveQueue.front();
            mRemoveQueue.pop_front();
        }
    }
    if (done) {
        mCb->onEnrollmentsRemoved(removed);
        return;
    }
    auto* engine = Engine::get().service();
    if (engine == nullptr) {
        onError(1, 0);
        return;
    }
    std::lock_guard<std::mutex> lock(Engine::get().callLock());
    engine->remove(faceId);
}

ndk::ScopedAStatus Session::getFeatures() {
    mCb->onFeaturesRetrieved({});
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::setFeature(const HardwareAuthToken&, Feature feature, bool) {
    mCb->onFeatureSet(feature);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::getAuthenticatorId() {
    uint64_t id = 0;
    if (auto* engine = Engine::get().service()) {
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->getAuthenticatorId(id);
    }
    mCb->onAuthenticatorIdRetrieved(static_cast<int64_t>(id));
    return ndk::ScopedAStatus::ok();
}

// The authenticator id comes from the trusted app; a weak sensor never binds keys to it.
ndk::ScopedAStatus Session::invalidateAuthenticatorId() {
    uint64_t id = 0;
    if (auto* engine = Engine::get().service()) {
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->getAuthenticatorId(id);
    }
    mCb->onAuthenticatorIdInvalidated(static_cast<int64_t>(id));
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::resetLockout(const HardwareAuthToken& hat) {
    if (auto* engine = Engine::get().service()) {
        hw_auth_token_t legacyHat;
        toLegacy(hat, legacyHat);
        std::lock_guard<std::mutex> lock(Engine::get().callLock());
        engine->resetLockout(&legacyHat);
    }
    mCb->onLockoutCleared();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::close() {
    bool running;
    {
        std::lock_guard<std::mutex> lock(mLock);
        running = mOperation == Operation::ENROLL || mOperation == Operation::AUTHENTICATE;
        mOperation = Operation::NONE;
        mRemoveQueue.clear();
    }
    if (running) cancel();
    mPreview.setWindow(nullptr);
    Engine::get().detach(this);
    mCb->onSessionClosed();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Session::onContextChanged(const OperationContext&) {
    return ndk::ScopedAStatus::ok();
}

void Session::finish() {
    {
        std::lock_guard<std::mutex> lock(mLock);
        mOperation = Operation::NONE;
        mStepsSent = 0;
        mInsufficientSince = {};
    }
    mPreview.setWindow(nullptr);
}

void Session::onEnrollResult(uint32_t faceId, uint32_t remaining) {
    // The engine reports the remaining percentage. The first result sends the first ring step, then one more at
    // each (steps - 1)th of the progress; the last segment is left to the final progress.
    const int steps = ringSteps();
    const int progress = 100 - static_cast<int>(std::min<uint32_t>(remaining, 100));
    int target = 1 + progress * (steps - 1) / 100;
    if (remaining > 0) target = std::min(target, steps - 1);
    int send;
    {
        std::lock_guard<std::mutex> lock(mLock);
        if (mOperation != Operation::ENROLL) return;
        send = std::max(0, target - mStepsSent);
        mStepsSent += send;
        mInsufficientSince = {};
    }
    for (int i = 0; i < send; ++i) {
        EnrollmentFrame frame;
        frame.data.acquiredInfo = AcquiredInfo::VENDOR;
        frame.data.vendorCode = kMiFaceInFrame;
        mCb->onEnrollmentFrame(frame);
    }
    // HyperOS takes any enrollment progress as the end of the enrollment: it fills its ring, shows the success
    // screen and cancels. Xiaomi's HAL reports progress once, at the end; so does this one.
    if (remaining > 0) return;
    finish();
    LOG(INFO) << "Enrolled face " << faceId;
    mCb->onEnrollmentProgress(static_cast<int32_t>(faceId), 0);
}

void Session::onAuthenticated(uint32_t faceId, const std::vector<uint8_t>& token) {
    int64_t operationId;
    {
        std::lock_guard<std::mutex> lock(mLock);
        if (mOperation != Operation::AUTHENTICATE) return;
        operationId = mOperationId;
    }
    if (faceId == 0) {
        mCb->onAuthenticationFailed();
        return;
    }
    finish();
    mCb->onAuthenticationSucceeded(static_cast<int32_t>(faceId), fromLegacy(token, operationId));
}

void Session::onAcquired(int32_t acquiredInfo, int32_t vendorCode) {
    Operation operation;
    {
        std::lock_guard<std::mutex> lock(mLock);
        operation = mOperation;
    }
    if (operation == Operation::AUTHENTICATE && acquiredInfo == kLegacyInsufficient) return;
    if (operation == Operation::ENROLL) {
        const auto now = std::chrono::steady_clock::now();
        std::lock_guard<std::mutex> lock(mLock);
        if (acquiredInfo != kLegacyInsufficient) {
            mInsufficientSince = {};
        } else {
            if (mInsufficientSince == std::chrono::steady_clock::time_point{}) mInsufficientSince = now;
            if (now - mInsufficientSince < kInsufficientHold) return;
        }
    }
    if (vendorCode == kSamsungAuthTooDark) {
        acquiredInfo = kLegacyTooDark;
        vendorCode = 0;
    }
    BaseFrame data;
    data.acquiredInfo = toAcquiredInfo(acquiredInfo);
    data.vendorCode = vendorCode;
    if (operation == Operation::ENROLL) {
        EnrollmentFrame frame;
        frame.data = data;
        mCb->onEnrollmentFrame(frame);
    } else if (operation == Operation::AUTHENTICATE) {
        AuthenticationFrame frame;
        frame.data = data;
        mCb->onAuthenticationFrame(frame);
    }
}

void Session::onError(int32_t error, int32_t vendorCode) {
    bool removing;
    {
        std::lock_guard<std::mutex> lock(mLock);
        removing = mOperation == Operation::REMOVE;
        mRemoveQueue.clear();
    }
    finish();
    if (error == kLegacyLockout) {
        mCb->onLockoutTimed(kLockoutMillis);
    } else if (error == kLegacyLockoutPermanent) {
        mCb->onLockoutPermanent();
    } else {
        LOG(INFO) << "Error " << error << " vendor " << vendorCode << (removing ? " while removing" : "");
        mCb->onError(toError(error), vendorCode);
    }
}

void Session::onRemoved(const std::vector<uint32_t>& removed) {
    {
        std::lock_guard<std::mutex> lock(mLock);
        if (mOperation != Operation::REMOVE) return;
        for (uint32_t id : removed) mRemoved.push_back(static_cast<int32_t>(id));
    }
    removeNext();
}

void Session::onEnumerate(const std::vector<uint32_t>& faceIds) {
    std::vector<int32_t> ids(faceIds.begin(), faceIds.end());
    // The HIDL convention reports "no faces" as a single id 0.
    ids.erase(std::remove(ids.begin(), ids.end(), 0), ids.end());
    mCb->onEnrollmentsEnumerated(ids);
}

void Session::onLockoutChanged(uint64_t durationMillis) {
    if (durationMillis == 0) {
        mCb->onLockoutCleared();
    } else {
        mCb->onLockoutTimed(static_cast<int64_t>(durationMillis));
    }
}

void Session::onPreview(const uint8_t* data, size_t size, int32_t width, int32_t height, int32_t format,
                        uint32_t orientation) {
    {
        std::lock_guard<std::mutex> lock(mLock);
        if (mOperation != Operation::ENROLL) return;
    }
    mPreview.onFrame(data, size, width, height, format, orientation);
}

}  // namespace aidl::android::hardware::biometrics::face
