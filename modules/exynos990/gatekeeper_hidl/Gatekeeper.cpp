/*
 * HyOS990: HIDL android.hardware.gatekeeper@1.0 service over the LineageOS TEEGRIS gatekeeper.
 *
 * TWRP/OrangeFox 12.1 only talks to the HIDL gatekeeper, while the LineageOS 24.0 y2s vendor
 * ships the AIDL one (android.hardware.gatekeeper-service.teegris), which needs a libbinder_ndk
 * newer than the recovery's. This file keeps the LineageOS TEEGRIS backend unchanged
 * (TeegrisGateKeeper.cpp/.h from LineageOS hardware/samsung aidl/gatekeeper/teegris, Apache-2.0,
 * fetched at a pinned commit by scripts/gatekeeper_build.sh) and exposes it through the HIDL 1.0
 * interface. The request/response mapping follows LineageOS GateKeeper.cpp (AIDL) and the AOSP
 * HIDL trusty gatekeeper (system/core/trusty/gatekeeper/trusty_gatekeeper.cpp, Android 11,
 * The Android Open Source Project, Apache-2.0).
 *
 * Copyright (C) 2026 At30c. Licensed under the Apache License, Version 2.0.
 */

#define LOG_TAG "android.hardware.gatekeeper@1.0-service.teegris"

#include <algorithm>
#include <cstdint>

#include <android-base/logging.h>
#include <android/hardware/gatekeeper/1.0/IGatekeeper.h>
#include <hidl/HidlTransportSupport.h>

#include "TeegrisGateKeeper.h"

using ::android::OK;
using ::android::sp;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;
using ::android::hardware::gatekeeper::V1_0::GatekeeperResponse;
using ::android::hardware::gatekeeper::V1_0::GatekeeperStatusCode;
using ::android::hardware::gatekeeper::V1_0::IGatekeeper;

namespace {

// The libgatekeeper messages take ownership of their buffers.
::gatekeeper::SizedBuffer toSizedBuffer(const hidl_vec<uint8_t>& vec) {
    if (vec.size() == 0 || vec.size() > UINT32_MAX) return {};
    auto* copy = new uint8_t[vec.size()];
    std::copy(vec.begin(), vec.end(), copy);
    return {copy, static_cast<uint32_t>(vec.size())};
}

class TeegrisGatekeeperHidl : public IGatekeeper {
  public:
    explicit TeegrisGatekeeperHidl(::gatekeeper::TeegrisGateKeeper& impl) : impl_(impl) {}

    Return<void> enroll(uint32_t uid, const hidl_vec<uint8_t>& currentPasswordHandle,
                        const hidl_vec<uint8_t>& currentPassword,
                        const hidl_vec<uint8_t>& desiredPassword, enroll_cb cb) override {
        GatekeeperResponse rsp{};
        if (desiredPassword.size() == 0 ||
            (currentPasswordHandle.size() != 0 &&
             currentPasswordHandle.size() != sizeof(::gatekeeper::password_handle_t))) {
            LOG(ERROR) << "enroll: invalid password or password handle size";
            rsp.code = GatekeeperStatusCode::ERROR_GENERAL_FAILURE;
            cb(rsp);
            return Void();
        }
        ::gatekeeper::EnrollRequest request(uid, toSizedBuffer(currentPasswordHandle),
                                            toSizedBuffer(desiredPassword),
                                            toSizedBuffer(currentPassword));
        ::gatekeeper::EnrollResponse response;
        impl_.Enroll(request, &response);
        if (response.error == ::gatekeeper::ERROR_RETRY) {
            rsp.code = GatekeeperStatusCode::ERROR_RETRY_TIMEOUT;
            rsp.timeout = response.retry_timeout;
        } else if (response.error != ::gatekeeper::ERROR_NONE) {
            LOG(ERROR) << "enroll: error " << response.error;
            rsp.code = GatekeeperStatusCode::ERROR_GENERAL_FAILURE;
        } else {
            rsp.code = GatekeeperStatusCode::STATUS_OK;
            rsp.data.setToExternal(
                    const_cast<uint8_t*>(response.enrolled_password_handle.Data<uint8_t>()),
                    response.enrolled_password_handle.size());
        }
        cb(rsp);
        return Void();
    }

    Return<void> verify(uint32_t uid, uint64_t challenge,
                        const hidl_vec<uint8_t>& enrolledPasswordHandle,
                        const hidl_vec<uint8_t>& providedPassword, verify_cb cb) override {
        GatekeeperResponse rsp{};
        if (enrolledPasswordHandle.size() != sizeof(::gatekeeper::password_handle_t)) {
            LOG(ERROR) << "verify: password handle has the wrong length";
            rsp.code = GatekeeperStatusCode::ERROR_GENERAL_FAILURE;
            cb(rsp);
            return Void();
        }
        LOG(INFO) << "verify: uid " << uid << ", handle " << enrolledPasswordHandle.size()
                  << " bytes, password " << providedPassword.size() << " bytes";
        ::gatekeeper::VerifyRequest request(uid, challenge, toSizedBuffer(enrolledPasswordHandle),
                                            toSizedBuffer(providedPassword));
        ::gatekeeper::VerifyResponse response;
        impl_.Verify(request, &response);
        if (response.error == ::gatekeeper::ERROR_RETRY) {
            rsp.code = GatekeeperStatusCode::ERROR_RETRY_TIMEOUT;
            rsp.timeout = response.retry_timeout;
        } else if (response.error != ::gatekeeper::ERROR_NONE) {
            LOG(ERROR) << "verify: error " << response.error;
            rsp.code = GatekeeperStatusCode::ERROR_GENERAL_FAILURE;
        } else {
            // The HIDL response carries the raw hw_auth_token_t.
            rsp.code = response.request_reenroll ? GatekeeperStatusCode::STATUS_REENROLL
                                                 : GatekeeperStatusCode::STATUS_OK;
            rsp.data.setToExternal(const_cast<uint8_t*>(response.auth_token.Data<uint8_t>()),
                                   response.auth_token.size());
        }
        cb(rsp);
        return Void();
    }

    Return<void> deleteUser(uint32_t /* uid */, deleteUser_cb cb) override {
        GatekeeperResponse rsp{};
        rsp.code = GatekeeperStatusCode::ERROR_NOT_IMPLEMENTED;
        cb(rsp);
        return Void();
    }

    Return<void> deleteAllUsers(deleteAllUsers_cb cb) override {
        GatekeeperResponse rsp{};
        rsp.code = GatekeeperStatusCode::ERROR_NOT_IMPLEMENTED;
        cb(rsp);
        return Void();
    }

  private:
    ::gatekeeper::TeegrisGateKeeper& impl_;
};

}  // namespace

int main() {
    ::android::hardware::configureRpcThreadpool(1, true /* callerWillJoin */);
    // Static storage: zero-initialized before the constructor. TeegrisGateKeeper leaves the
    // reserved words of its sized_buffer members (the memref offsets libteecl reads) without an
    // initializer; on the stack they held garbage and copy_buffer_to_shared() aborted ("bad
    // parameters", offset + size beyond the shared memory) on the first verify.
    static ::gatekeeper::TeegrisGateKeeper implementation;
    sp<IGatekeeper> gatekeeper = new TeegrisGatekeeperHidl(implementation);
    CHECK_EQ(gatekeeper->registerAsService(), OK) << "could not register the gatekeeper";
    ::android::hardware::joinRpcThreadpool();
    return -1;  // Should never get here.
}
