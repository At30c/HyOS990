/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#pragma once

#include <aidl/android/hardware/biometrics/face/BnFace.h>

namespace aidl::android::hardware::biometrics::face {

class Face : public BnFace {
  public:
    ndk::ScopedAStatus getSensorProps(std::vector<SensorProps>* _aidl_return) override;
    ndk::ScopedAStatus createSession(int32_t sensorId, int32_t userId, const std::shared_ptr<ISessionCallback>& cb,
                                     std::shared_ptr<ISession>* _aidl_return) override;
};

}  // namespace aidl::android::hardware::biometrics::face
