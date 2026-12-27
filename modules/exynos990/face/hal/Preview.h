/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 *
 * HyOS990 face HAL: the enrollment preview. HyperOS passes the preview Surface of its enrollment screen to
 * ISession.enrollWithOptions (FaceEnrollOptions.surfacePreview); the Samsung engine sends the preview frames the
 * SEC_FR trusted app makes from the secure camera (NV21, 640x480, sensor orientation 270) through the Samsung
 * callback. Each frame is converted to RGBA into a window buffer as it comes, landscape, and the rotation and
 * mirror of the front camera are left to the buffer transform, the way the camera service fills that Surface for
 * Xiaomi's own HAL.
 */
#pragma once

#include <android/native_window.h>

#include <cstddef>
#include <cstdint>
#include <mutex>

namespace aidl::android::hardware::biometrics::face {

class Preview {
  public:
    ~Preview();
    // Takes a reference on the window; nullptr releases the current one.
    void setWindow(ANativeWindow* window);
    void onFrame(const uint8_t* data, size_t size, int32_t width, int32_t height, int32_t format,
                 uint32_t orientation);

  private:
    std::mutex mLock;
    ANativeWindow* mWindow = nullptr;
    int32_t mWidth = 0;
    int32_t mHeight = 0;
};

}  // namespace aidl::android::hardware::biometrics::face
