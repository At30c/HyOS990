/*
 * Copyright (C) 2026 At30c
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#define LOG_TAG "HyosFacePreview"

#include "Preview.h"

#include <android-base/logging.h>
#include <android-base/properties.h>
#include <android/hardware_buffer.h>

#include <algorithm>

namespace aidl::android::hardware::biometrics::face {

namespace {

// NATIVE_WINDOW_TRANSFORM_* (system/window.h): flips first, then the 90 degree rotation.
constexpr int32_t kFlipH = 1;
constexpr int32_t kFlipV = 2;
constexpr int32_t kRot90 = 4;

// The picture the Samsung framework draws: rotated clockwise by the sensor orientation, then mirrored. As a buffer
// transform (mirror first): mirror then rotate by the opposite angle, F_h R(a) = R(-a) F_h.
int32_t frontTransform(uint32_t orientation) {
    switch (orientation % 360) {
        case 90: return kFlipV | kRot90;   // F_h, then R(270) = F_h F_h F_v R(90)
        case 180: return kFlipV;           // F_h, then R(180) = F_h F_h F_v
        case 270: return kFlipH | kRot90;  // F_h, then R(90)
        default: return kFlipH;
    }
}

inline uint8_t clamp8(int value) {
    return static_cast<uint8_t>(std::clamp(value, 0, 255));
}

// NV21 (Y plane, then interleaved V/U at half resolution) to RGBA, BT.601 limited range.
void nv21ToRgba(const uint8_t* src, int32_t width, int32_t height, bool swapUv, uint8_t* dst, int32_t stride) {
    const uint8_t* chroma = src + static_cast<size_t>(width) * height;
    const int vIndex = swapUv ? 1 : 0;
    const int uIndex = swapUv ? 0 : 1;
    for (int32_t y = 0; y < height; y++) {
        const uint8_t* luma = src + static_cast<size_t>(y) * width;
        const uint8_t* row = chroma + static_cast<size_t>(y / 2) * width;
        uint8_t* out = dst + static_cast<size_t>(y) * stride * 4;
        for (int32_t x = 0; x < width; x++) {
            const int c = (static_cast<int>(luma[x]) - 16) * 298;
            const int v = static_cast<int>(row[(x & ~1) + vIndex]) - 128;
            const int u = static_cast<int>(row[(x & ~1) + uIndex]) - 128;
            out[x * 4 + 0] = clamp8((c + 409 * v + 128) >> 8);
            out[x * 4 + 1] = clamp8((c - 100 * u - 208 * v + 128) >> 8);
            out[x * 4 + 2] = clamp8((c + 516 * u + 128) >> 8);
            out[x * 4 + 3] = 255;
        }
    }
}

}  // namespace

Preview::~Preview() {
    setWindow(nullptr);
}

void Preview::setWindow(ANativeWindow* window) {
    std::lock_guard<std::mutex> lock(mLock);
    if (window != nullptr) ANativeWindow_acquire(window);
    if (mWindow != nullptr) ANativeWindow_release(mWindow);
    mWindow = window;
    mWidth = mHeight = 0;
}

void Preview::onFrame(const uint8_t* data, size_t size, int32_t width, int32_t height, int32_t format,
                      uint32_t orientation) {
    if (data == nullptr || width <= 0 || height <= 0 || size < static_cast<size_t>(width) * height * 3 / 2) return;
    std::lock_guard<std::mutex> lock(mLock);
    if (mWindow == nullptr) return;
    if (width != mWidth || height != mHeight) {
        if (ANativeWindow_setBuffersGeometry(mWindow, width, height, AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM) != 0) {
            LOG(WARNING) << "Preview window refused " << width << "x" << height;
            return;
        }
        // A property overrides the transform for tests.
        const int32_t transform =
                ::android::base::GetIntProperty("debug.hyos.face_preview.transform", frontTransform(orientation));
        ANativeWindow_setBuffersTransform(mWindow, transform);
        mWidth = width;
        mHeight = height;
        LOG(INFO) << "Preview " << width << "x" << height << " format " << format << " orientation " << orientation
                  << " transform " << transform;
    }
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(mWindow, &buffer, nullptr) != 0) return;
    if (buffer.width >= width && buffer.height >= height) {
        nv21ToRgba(data, width, height, ::android::base::GetBoolProperty("debug.hyos.face_preview.swap_uv", false),
                   static_cast<uint8_t*>(buffer.bits), buffer.stride);
    }
    ANativeWindow_unlockAndPost(mWindow);
}

}  // namespace aidl::android::hardware::biometrics::face
