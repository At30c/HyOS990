// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
//
// HyOS990: AIDL allocator V2 (android.hardware.graphics.allocator.IAllocator/default) over Arm's
// HIDL gralloc 4.0 of the LineageOS vendor, loaded in this process (backend4.h). The HyperOS libui
// and the Xiaomi MIVI camera core use the AIDL allocator and the Stable-C mapper it names
// (mapper.exynos990_compat.so, mapper4.cpp); the HIDL allocator 4.0 service keeps running for the
// clients that still ask for it. By At30c, GPL-3.0-or-later.

#include <aidl/android/hardware/common/NativeHandle.h>
#include <aidl/android/hardware/graphics/allocator/AllocationError.h>
#include <aidl/android/hardware/graphics/allocator/AllocationResult.h>
#include <aidl/android/hardware/graphics/allocator/BnAllocator.h>
#include <android/binder_ibinder.h>
#include <android/binder_status.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "gralloc4/allocator4_logic.h"
#include "gralloc4/backend4.h"

extern "C" int __android_log_print(int priority, const char* tag, const char* format, ...);
extern "C" void ABinderProcess_setThreadPoolMaxThreadCount(uint32_t numThreads);
extern "C" void ABinderProcess_joinThreadPool(void);
extern "C" binder_status_t AServiceManager_addService(AIBinder* binder, const char* instance);
#define LOGE(...) __android_log_print(6, "HyosAllocator4", __VA_ARGS__)

namespace {

namespace allocator = aidl::android::hardware::graphics::allocator;
namespace g4 = hyos::gralloc4;
using aidl::android::hardware::common::NativeHandle;
using allocator::AllocationError;
using allocator::AllocationResult;
using allocator::BufferDescriptorInfo;

ndk::ScopedAStatus failed(g4::Failure failure, const char* what) {
    AllocationError error = AllocationError::NO_RESOURCES;
    if (failure == g4::Failure::kBadDescriptor) error = AllocationError::BAD_DESCRIPTOR;
    if (failure == g4::Failure::kUnsupported) error = AllocationError::UNSUPPORTED;
    LOGE("%s", what);
    return ndk::ScopedAStatus::fromServiceSpecificErrorWithMessage(static_cast<int32_t>(error), what);
}

bool readNoGpuOnlyAfbc() {
    char value[PROP_VALUE_MAX] = {};
    __system_property_get("ro.vendor.hyos.gralloc.no_gpu_only_afbc", value);
    return std::string(value) == "true" || std::string(value) == "1";
}

g4::Request requestOf(const BufferDescriptorInfo& info) {
    g4::Request r;
    r.name = reinterpret_cast<const int8_t*>(info.name.data());  // byte[128]: std::array<uint8_t, 128>
    r.nameSize = info.name.size();
    r.width = info.width;
    r.height = info.height;
    r.layerCount = info.layerCount;
    r.format = static_cast<int32_t>(info.format);
    r.usage = static_cast<int64_t>(info.usage);
    r.reservedSize = info.reservedSize;
    r.additionalOptions = info.additionalOptions.size();
    return r;
}

// The stride of the result is the one the Stable-C mapper answers for STRIDE (allocator4_logic.h);
// a difference from Arm's is logged (the first 32 times), for the device checks.
uint32_t resultStride(g4::Backend* backend, uint32_t armStride, const std::vector<native_handle_t*>& buffers,
                      int32_t format) {
    static std::atomic<int> logged{0};
    const uint32_t own = g4::allocationStride(backend, buffers.empty() ? nullptr : buffers.front(), armStride);
    if (own != armStride && logged.fetch_add(1) < 32)
        __android_log_print(5, "HyosAllocator4", "format 0x%x: stride %u from the plane layout, Arm's %u", format,
                            own, armStride);
    return own;
}

// The handles' descriptors move into the parcelables (no extra dup); the handles are deleted.
void toResult(uint32_t stride, std::vector<native_handle_t*>& buffers, AllocationResult* result) {
    result->stride = static_cast<int32_t>(stride);
    result->buffers.clear();
    result->buffers.reserve(buffers.size());
    for (native_handle_t* h : buffers) {
        NativeHandle parcelable;
        parcelable.fds.reserve(h->numFds);
        for (int i = 0; i < h->numFds; ++i) parcelable.fds.emplace_back(h->data[i]);
        parcelable.ints.assign(h->data + h->numFds, h->data + h->numFds + h->numInts);
        native_handle_delete(h);
        result->buffers.emplace_back(std::move(parcelable));
    }
    buffers.clear();
}

class Allocator4 final : public allocator::BnAllocator {
  public:
    explicit Allocator4(g4::Backend* backend) : backend_(backend) {}

    // AIDL V1 callers send an IMapper@4.0 descriptor: Arm's allocator takes it as it is.
    ndk::ScopedAStatus allocate(const std::vector<uint8_t>& descriptor, int32_t count,
                                AllocationResult* result) override {
        if (!result || count <= 0 || count > 64) return failed(g4::Failure::kBadDescriptor, "invalid allocate request");
        uint32_t stride = 0;
        std::vector<native_handle_t*> buffers;
        const g4::Failure f = g4::failureOf(
                backend_->allocateDescriptor(descriptor, static_cast<uint32_t>(count), &stride, &buffers));
        if (f != g4::Failure::kNone) return failed(f, "gralloc 4 allocation (descriptor) failed");
        toResult(resultStride(backend_, stride, buffers, -1), buffers, result);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus allocate2(const BufferDescriptorInfo& info, int32_t count,
                                 AllocationResult* result) override {
        if (!result || count <= 0 || count > 64) return failed(g4::Failure::kBadDescriptor, "invalid allocate2 request");
        g4::DescriptorInfo d;
        g4::Failure f = g4::toDescriptorInfo(requestOf(info), noGpuOnlyAfbc_, &d);
        if (f != g4::Failure::kNone) return failed(f, "descriptor refused");
        uint32_t stride = 0;
        std::vector<native_handle_t*> buffers;
        f = g4::failureOf(backend_->allocate(d, static_cast<uint32_t>(count), &stride, &buffers));
        if (f != g4::Failure::kNone) {
            __android_log_print(6, "HyosAllocator4", "allocate %ux%u format %d usage 0x%llx x%d failed", d.width,
                                d.height, d.format, static_cast<unsigned long long>(d.usage), count);
            return failed(f, "gralloc 4 allocation failed");
        }
        toResult(resultStride(backend_, stride, buffers, d.format), buffers, result);
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus isSupported(const BufferDescriptorInfo& info, bool* supported) override {
        if (!supported) return ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
        *supported = false;
        g4::DescriptorInfo d;
        if (g4::toDescriptorInfo(requestOf(info), noGpuOnlyAfbc_, &d) != g4::Failure::kNone)
            return ndk::ScopedAStatus::ok();
        if (backend_->isSupported(d, supported) != g4::kNone) *supported = false;
        return ndk::ScopedAStatus::ok();
    }

    ndk::ScopedAStatus getIMapperLibrarySuffix(std::string* suffix) override {
        if (!suffix) return ndk::ScopedAStatus::fromExceptionCode(EX_NULL_POINTER);
        *suffix = "exynos990_compat";
        return ndk::ScopedAStatus::ok();
    }

  private:
    g4::Backend* const backend_;
    const bool noGpuOnlyAfbc_ = readNoGpuOnlyAfbc();
};

}  // namespace

int main() {
    const char* error = nullptr;
    g4::Backend* backend = g4::hidl4Backend(true, &error);
    if (!backend) {
        LOGE("Arm gralloc 4.0 not loaded: %s", error ? error : "unknown");
        return 1;
    }
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    auto service = ndk::SharedRefBase::make<Allocator4>(backend);
    const std::string instance = std::string(allocator::IAllocator::descriptor) + "/default";
    const binder_status_t status = AServiceManager_addService(service->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        LOGE("unable to register %s: %d", instance.c_str(), status);
        return 1;
    }
    ABinderProcess_joinThreadPool();
    return 0;
}
