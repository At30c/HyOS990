/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define LOG_TAG "HyosFaceEngine"

#include "Engine.h"

#include "Session.h"

#include <android-base/logging.h>
#include <hidlmemory/mapping.h>

namespace aidl::android::hardware::biometrics::face {

namespace {

using ::android::sp;
using ::android::hardware::hidl_memory;
using ::android::hardware::hidl_vec;
using ::android::hardware::Return;
using ::android::hardware::Void;
using ::android::hardware::biometrics::face::V1_0::FaceAcquiredInfo;
using ::android::hardware::biometrics::face::V1_0::FaceError;
using ::android::hidl::memory::V1_0::IMemory;

std::vector<uint32_t> toVector(const hidl_vec<uint32_t>& ids) {
    return std::vector<uint32_t>(ids.begin(), ids.end());
}

// The Samsung client callback. The engine calls it from its own threads, in process.
class SamsungCallback : public ::android::FaceService::Callback {
  public:
    Return<void> onEnrollResult(uint64_t, uint32_t faceId, int32_t, uint32_t remaining) override {
        if (auto s = Engine::get().session()) s->onEnrollResult(faceId, remaining);
        return Void();
    }
    Return<void> onAuthenticated(uint64_t, uint32_t faceId, int32_t, const hidl_vec<uint8_t>& token) override {
        if (auto s = Engine::get().session()) s->onAuthenticated(faceId, token);
        return Void();
    }
    Return<void> onAcquired(uint64_t, int32_t, FaceAcquiredInfo info, int32_t vendorCode) override {
        if (auto s = Engine::get().session()) s->onAcquired(static_cast<int32_t>(info), vendorCode);
        return Void();
    }
    Return<void> onError(uint64_t, int32_t, FaceError error, int32_t vendorCode) override {
        if (auto s = Engine::get().session()) s->onError(static_cast<int32_t>(error), vendorCode);
        return Void();
    }
    Return<void> onRemoved(uint64_t, const hidl_vec<uint32_t>& removed, int32_t) override {
        if (auto s = Engine::get().session()) s->onRemoved(toVector(removed));
        return Void();
    }
    Return<void> onEnumerate(uint64_t, const hidl_vec<uint32_t>& faceIds, int32_t) override {
        if (auto s = Engine::get().session()) s->onEnumerate(toVector(faceIds));
        return Void();
    }
    Return<void> onLockoutChanged(uint64_t duration) override {
        if (auto s = Engine::get().session()) s->onLockoutChanged(duration);
        return Void();
    }
    Return<void> sehOnPreviewUpdated(const hidl_vec<uint8_t>& data, int32_t width, int32_t height, int32_t format,
                                     uint32_t orientation) override {
        if (auto s = Engine::get().session()) s->onPreview(data.data(), data.size(), width, height, format, orientation);
        return Void();
    }
    Return<void> sehOnAuthenticated(uint64_t, uint32_t faceId, int32_t, const hidl_vec<uint8_t>& token,
                                    const hidl_vec<uint8_t>&) override {
        if (auto s = Engine::get().session()) s->onAuthenticated(faceId, token);
        return Void();
    }
    Return<void> sehOnPreviewFrame(const hidl_memory& data, int32_t width, int32_t height, int32_t format,
                                   uint32_t orientation) override {
        auto s = Engine::get().session();
        if (!s) return Void();
        sp<IMemory> memory = ::android::hardware::mapMemory(data);
        if (memory == nullptr) return Void();
        memory->read();
        s->onPreview(static_cast<const uint8_t*>(static_cast<void*>(memory->getPointer())),
                     static_cast<size_t>(memory->getSize()), width, height, format, orientation);
        memory->commit();
        return Void();
    }
};

}  // namespace

Engine& Engine::get() {
    static Engine engine;
    return engine;
}

bool Engine::init() {
    std::lock_guard<std::mutex> lock(mCallLock);
    if (mService != nullptr) return true;
    ::android::IFaceService* pointer = nullptr;
    int status = ::android::FaceService::getPointer(&pointer);
    if (pointer == nullptr) {
        LOG(ERROR) << "Samsung face engine not available (" << status << ")";
        return false;
    }
    // FaceService derives from IFaceService first: the interface pointer is the object.
    mService = reinterpret_cast<::android::FaceService*>(pointer);
    mCallback = new SamsungCallback();
    uint64_t deviceId = 0;
    status = mService->setNotifyCallback(mCallback, deviceId);
    LOG(INFO) << "Samsung face engine ready, callback " << status << ", device " << deviceId;
    return true;
}

void Engine::attach(const std::shared_ptr<Session>& session) {
    std::lock_guard<std::mutex> lock(mSessionLock);
    mSession = session;
}

void Engine::detach(const Session* session) {
    std::lock_guard<std::mutex> lock(mSessionLock);
    if (mSession.lock().get() == session) mSession.reset();
}

std::shared_ptr<Session> Engine::session() {
    std::lock_guard<std::mutex> lock(mSessionLock);
    return mSession.lock();
}

}  // namespace aidl::android::hardware::biometrics::face
