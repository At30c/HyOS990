// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// HyOS990: the translation of the AIDL allocator V2 requests to Arm's gralloc 4.0
// (allocator4_service.cpp), without AIDL types so the host test checks it.

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "gralloc4/backend4.h"
#include "gralloc4/metadata4.h"

namespace hyos::gralloc4 {

// How a request failed, before the service turns it into an AllocationError.
enum class Failure { kNone, kBadDescriptor, kNoResources, kUnsupported };

// android.hardware.graphics.common.BufferUsage bits used below.
inline constexpr uint64_t kCpuReadMask = 0xfULL;
inline constexpr uint64_t kCpuWriteMask = 0xf0ULL;
inline constexpr uint64_t kGpuTexture = 1ULL << 8;
inline constexpr uint64_t kGpuRenderTarget = 1ULL << 9;
inline constexpr uint64_t kComposerOverlay = 1ULL << 11;
inline constexpr uint64_t kComposerClientTarget = 1ULL << 12;
inline constexpr uint64_t kProtected = 1ULL << 14;
inline constexpr uint64_t kComposerCursor = 1ULL << 15;
inline constexpr uint64_t kVideoEncoder = 1ULL << 16;
inline constexpr uint64_t kCameraOutput = 1ULL << 17;
inline constexpr uint64_t kCameraInput = 1ULL << 18;
inline constexpr uint64_t kVideoDecoder = 1ULL << 22;

// Arm Mali gralloc private usage MALI_GRALLOC_USAGE_NO_AFBC (BufferUsage VENDOR bit 29), added to
// GPU-only requests when ro.vendor.hyos.gralloc.no_gpu_only_afbc is on: the same rule as the
// gralloc1 allocator_service.cpp (Exynos 9611 Mali-G72, PassBlur of the HyperOS launcher).
inline constexpr uint64_t kMaliNoAfbcUsage = 1ULL << 29;

inline bool isGpuOnly(uint64_t usage) {
    const uint64_t gpu = kGpuTexture | kGpuRenderTarget;
    const uint64_t other = kCpuReadMask | kCpuWriteMask | kComposerOverlay | kComposerClientTarget |
                           kComposerCursor | kProtected | kVideoEncoder | kVideoDecoder | kCameraOutput |
                           kCameraInput;
    return (usage & gpu) != 0 && (usage & other) == 0;
}

// The fields of AIDL BufferDescriptorInfo.
struct Request {
    const int8_t* name = nullptr;  // byte[128], NUL-terminated when shorter
    size_t nameSize = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t layerCount = 0;
    int32_t format = 0;
    int64_t usage = 0;
    int64_t reservedSize = 0;
    size_t additionalOptions = 0;
};

// Gralloc 4 has no additional options: a request with any is UNSUPPORTED, as AIDL asks for
// unknown options.
inline Failure toDescriptorInfo(const Request& r, bool noGpuOnlyAfbc, DescriptorInfo* out) {
    if (r.width <= 0 || r.height <= 0 || r.layerCount <= 0 || r.reservedSize < 0) return Failure::kBadDescriptor;
    if (r.additionalOptions) return Failure::kUnsupported;
    size_t length = 0;
    while (r.name && length < r.nameSize && r.name[length]) ++length;
    out->name.assign(reinterpret_cast<const char*>(r.name), length);
    out->width = static_cast<uint32_t>(r.width);
    out->height = static_cast<uint32_t>(r.height);
    out->layerCount = static_cast<uint32_t>(r.layerCount);
    out->format = r.format;
    uint64_t usage = static_cast<uint64_t>(r.usage);
    if (noGpuOnlyAfbc && isGpuOnly(usage)) usage |= kMaliNoAfbcUsage;
    out->usage = usage;
    out->reservedSize = static_cast<uint64_t>(r.reservedSize);
    return Failure::kNone;
}

// The stride AllocationResult carries: strideFor() on the WIDTH and PLANE_LAYOUTS of the new buffer,
// read the way the Stable-C mapper reads them for STRIDE (mapper4.cpp), so the two always agree (the
// HyperOS libui refuses an import whose STRIDE differs). fallback (Arm's stride) only when the buffer
// cannot be imported here.
inline uint32_t allocationStride(Backend* b, const native_handle_t* raw, uint32_t fallback) {
    buffer_handle_t imported = nullptr;
    if (!raw || b->importBuffer(raw, &imported) != kNone || !imported) return fallback;
    std::vector<uint8_t> value, planes;
    uint64_t width = 0;
    uint32_t stride = fallback;
    if (b->get(imported, {kStandardName, kWidth}, &value) == kNone && decodeStandardInteger(value, kWidth, &width)) {
        if (b->get(imported, {kStandardName, kPlaneLayouts}, &planes) != kNone) planes.clear();
        stride = strideFor(planes, static_cast<uint32_t>(width));
    }
    b->freeBuffer(imported);
    return stride;
}

// A gralloc 4 error of createDescriptor or allocate.
inline Failure failureOf(int32_t error) {
    switch (error) {
        case kNone: return Failure::kNone;
        case kBadDescriptor:
        case kBadValue: return Failure::kBadDescriptor;
        case kUnsupported: return Failure::kUnsupported;
        default: return Failure::kNoResources;
    }
}

}  // namespace hyos::gralloc4
