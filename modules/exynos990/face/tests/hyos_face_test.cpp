// Build (from the HyOS990 root, after scripts/audio_build.sh has prepared the audio sources and hidl-gen):
//   S=out/tools/audio-lineage/base-lineage-20.0; C=out/face-client
//   git -C $S/hardware/interfaces show HEAD:biometrics/face/1.0/<types|IBiometricsFace|IBiometricsFaceClientCallback>.hal
//       > $C/src/hardware/interfaces/biometrics/face/1.0/...
//   out/audio/y2slte/host-clang/hidl-gen -o $C/gen -L c++-headers -r android.hardware:$C/src/hardware/interfaces \
//       -r android.hidl:$S/system/libhidl/transport android.hardware.biometrics.face@1.0
//   $NDK/.../clang++ --target=aarch64-linux-android30 -std=c++17 -D_LIBCPP_ABI_NAMESPACE=__1 -fno-rtti -fno-exceptions
//       -include cstdint -I$C/gen -Iout/audio/y2slte/generated -I<libhidl base/transport, libhwbinder, libutils, libcutils,
//       libbase, liblog, libsystem, libfmq include dirs of $S> hyos_face_test.cpp -nostdlib++ <the phone's /system/lib64
//       libc++, libhidlbase, libutils, liblog, libcutils, libbase and the vendor android.hardware.biometrics.face@1.0.so>
// Run as root: LD_LIBRARY_PATH=/vendor/lib64:/system/lib64 ./hyos_face_test enumerate|id|auth [SECONDS]
// HyOS990: test client for a HIDL android.hardware.biometrics.face@1.0 HAL (the Samsung face service on the S20+).
// Usage: hyos_face_test enumerate | id | auth [SECONDS] | enroll [SECONDS]
// enroll sends a hardware auth token built here (the generated challenge, an invalid HMAC): it shows how far
// the HAL goes before the token check, not a real enrollment.
// By At30c, Apache-2.0.
#include <android/hardware/biometrics/face/1.0/IBiometricsFace.h>
#include <hidl/HidlTransportSupport.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>
#include <vector>

using android::sp;
using android::hardware::hidl_string;
using android::hardware::hidl_vec;
using android::hardware::Return;
using android::hardware::Void;
using namespace android::hardware::biometrics::face::V1_0;

static const char *status_name(Status s) {
    switch (s) {
        case Status::OK: return "OK";
        case Status::ILLEGAL_ARGUMENT: return "ILLEGAL_ARGUMENT";
        case Status::OPERATION_NOT_SUPPORTED: return "OPERATION_NOT_SUPPORTED";
        case Status::INTERNAL_ERROR: return "INTERNAL_ERROR";
        case Status::NOT_ENROLLED: return "NOT_ENROLLED";
    }
    return "?";
}

struct Callback : public IBiometricsFaceClientCallback {
    Return<void> onEnrollResult(uint64_t, uint32_t faceId, int32_t userId, uint32_t remaining) override {
        printf("callback: enroll result face %u user %d remaining %u\n", faceId, userId, remaining); fflush(stdout); return Void();
    }
    Return<void> onAuthenticated(uint64_t, uint32_t faceId, int32_t userId, const hidl_vec<uint8_t> &token) override {
        printf("callback: authenticated face %u user %d token %zu bytes\n", faceId, userId, token.size()); fflush(stdout); return Void();
    }
    Return<void> onAcquired(uint64_t, int32_t userId, FaceAcquiredInfo info, int32_t vendorCode) override {
        printf("callback: acquired %d vendor %d user %d\n", static_cast<int>(info), vendorCode, userId); fflush(stdout); return Void();
    }
    Return<void> onError(uint64_t, int32_t userId, FaceError error, int32_t vendorCode) override {
        printf("callback: error %d vendor %d user %d\n", static_cast<int>(error), vendorCode, userId); fflush(stdout); return Void();
    }
    Return<void> onRemoved(uint64_t, const hidl_vec<uint32_t> &removed, int32_t userId) override {
        printf("callback: removed %zu faces user %d\n", removed.size(), userId); fflush(stdout); return Void();
    }
    Return<void> onEnumerate(uint64_t, const hidl_vec<uint32_t> &faceIds, int32_t userId) override {
        printf("callback: enumerate %zu faces user %d\n", faceIds.size(), userId); fflush(stdout); return Void();
    }
    Return<void> onLockoutChanged(uint64_t duration) override {
        printf("callback: lockout changed %llu ms\n", static_cast<unsigned long long>(duration)); fflush(stdout); return Void();
    }
};

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "enumerate";
    int seconds = argc > 2 ? atoi(argv[2]) : 10;
    android::hardware::configureRpcThreadpool(2, false);
    sp<IBiometricsFace> face = IBiometricsFace::getService();
    if (face == nullptr) { fprintf(stderr, "no IBiometricsFace/default\n"); return 1; }
    sp<Callback> cb = new Callback();
    face->setCallback(cb, [](const OptionalUint64 &r) {
        printf("setCallback: %s device id %llu\n", status_name(r.status), static_cast<unsigned long long>(r.value));
    });
    Return<Status> user = face->setActiveUser(0, hidl_string("/data/vendor_de/0/facedata"));
    printf("setActiveUser: %s\n", user.isOk() ? status_name(user) : user.description().c_str());
    if (!strcmp(mode, "id")) {
        face->getAuthenticatorId([](const OptionalUint64 &r) {
            printf("getAuthenticatorId: %s %llu\n", status_name(r.status), static_cast<unsigned long long>(r.value));
        });
    } else if (!strcmp(mode, "enumerate")) {
        Return<Status> s = face->enumerate();
        printf("enumerate: %s\n", s.isOk() ? status_name(s) : s.description().c_str());
    } else if (!strcmp(mode, "auth")) {
        Return<Status> s = face->authenticate(0);
        printf("authenticate: %s\n", s.isOk() ? status_name(s) : s.description().c_str());
    } else if (!strcmp(mode, "enroll")) {
        uint64_t challenge = 0;
        face->generateChallenge(60, [&](const OptionalUint64 &r) {
            printf("generateChallenge: %s %llu\n", status_name(r.status), static_cast<unsigned long long>(r.value));
            challenge = r.value;
        });
        // hw_auth_token_t: version, challenge, user_id, authenticator_id, authenticator_type (big endian),
        // timestamp (big endian), hmac[32]: 69 bytes.
        std::vector<uint8_t> hat(69, 0);
        memcpy(&hat[1], &challenge, sizeof(challenge));
        hat[28] = 1;  // HW_AUTH_PASSWORD, big endian
        Return<Status> s = face->enroll(hat, static_cast<uint32_t>(seconds), hidl_vec<Feature>());
        printf("enroll: %s\n", s.isOk() ? status_name(s) : s.description().c_str());
    } else {
        fprintf(stderr, "unknown mode %s\n", mode); return 2;
    }
    fflush(stdout);
    sleep(seconds);
    if (!strcmp(mode, "auth") || !strcmp(mode, "enroll")) {
        Return<Status> c = face->cancel();
        printf("cancel: %s\n", c.isOk() ? status_name(c) : c.description().c_str());
        sleep(2);
    }
    return 0;
}
