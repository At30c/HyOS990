/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990 face HAL: the Samsung engine (android::FaceService of libFaceService.so) and the Samsung client
 * callback it reports to, implemented here in process and routed to the current AIDL session.
 */
#pragma once

#include <memory>
#include <mutex>

#include "SamsungFaceService.h"

namespace aidl::android::hardware::biometrics::face {

class Session;

class Engine {
  public:
    static Engine& get();

    // Creates the Samsung engine singleton and registers the callback; false if the engine is missing.
    bool init();
    // The engine, with its calls serialized by the returned lock; nullptr before a successful init().
    ::android::FaceService* service() const { return mService; }
    std::mutex& callLock() { return mCallLock; }

    void attach(const std::shared_ptr<Session>& session);
    void detach(const Session* session);
    std::shared_ptr<Session> session();

  private:
    Engine() = default;

    ::android::FaceService* mService = nullptr;
    ::android::sp<::android::FaceService::Callback> mCallback;
    std::mutex mCallLock;
    std::mutex mSessionLock;
    std::weak_ptr<Session> mSession;
};

}  // namespace aidl::android::hardware::biometrics::face
