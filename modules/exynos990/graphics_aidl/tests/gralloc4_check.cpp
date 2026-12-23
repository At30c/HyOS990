// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
//
// HyOS990: hyos_gralloc4_check, the device test of the AIDL graphics chain over gralloc 4
// (src/gralloc4). For each format the camera, the codecs and the display use it allocates one
// buffer through the AIDL allocator service, imports it with the installed Stable-C mapper
// (mapper.exynos990_compat.so) and checks:
// - WIDTH, HEIGHT, PIXEL_FORMAT_REQUESTED and STRIDE against the request and AllocationResult;
// - PLANE_LAYOUTS byte for byte against Arm's HIDL mapper 4.0 called directly on the same handle;
// - ALLOCATION_SIZE no larger than Arm's and than the DMA-BUF in data[0];
// - a metadata query on the raw (not imported) handle;
// - a CPU write of every plane row 0 read back after unlock and a second lock.
// Run as root, with the vendor libraries first (the Arm mapper's own):
// adb shell su -c 'LD_LIBRARY_PATH=/vendor/lib64 /data/local/tmp/hyos_gralloc4_check'.
// By At30c, GPL-3.0-or-later.

#include <aidl/android/hardware/graphics/allocator/IAllocator.h>
#include <android/binder_manager.h>
#include <android/hardware/graphics/mapper/IMapper.h>
#include <dlfcn.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

#include "gralloc4/backend4.h"
#include "gralloc4/metadata4.h"

namespace allocator = aidl::android::hardware::graphics::allocator;
using namespace hyos::gralloc4;

namespace {

int failures = 0;
#define CHECK(cond, ...)                         \
    do {                                         \
        const bool passed_ = (cond);             \
        printf("  %s: ", passed_ ? "ok" : "FAIL"); \
        printf(__VA_ARGS__);                     \
        printf("\n");                            \
        if (!passed_) ++failures;                \
    } while (0)

struct Case {
    const char* name;
    int32_t format;
    int32_t width, height;
    uint64_t usage;
    bool required;  // a format the system cannot work without
};

// BufferUsage: CPU_READ_OFTEN 0x3, CPU_WRITE_OFTEN 0x30, GPU_TEXTURE 0x100, GPU_RENDER_TARGET 0x200,
// COMPOSER_OVERLAY 0x800, VIDEO_ENCODER 0x10000, CAMERA_OUTPUT 0x20000.
const Case kCases[] = {
        {"RGBA_8888 GPU+CPU", 1, 1080, 2400, 0x333, true},
        {"RGBA_8888 GPU only", 1, 1080, 2400, 0x300, true},
        {"YCbCr_420_888 camera", 0x23, 4032, 3024, 0x20033, true},
        {"NV21 (YCrCb_420_SP) camera", 0x11, 1920, 1080, 0x20033, true},
        {"Exynos NV12M (0x105) video", 0x105, 1920, 1080, 0x30033, false},
        {"RAW16 camera", 0x20, 4032, 3024, 0x20033, true},
        {"BLOB (JPEG) camera", 0x21, 8 << 20, 1, 0x20033, true},
        {"IMPLEMENTATION_DEFINED preview", 0x22, 1920, 1080, 0x20900, true},
};

std::vector<uint8_t> standard(const AIMapper* m, buffer_handle_t b, int64_t type) {
    const int32_t size = m->v5.getStandardMetadata(b, type, nullptr, 0);
    if (size <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(size));
    if (m->v5.getStandardMetadata(b, type, v.data(), v.size()) != size) return {};
    return v;
}

bool integer(const AIMapper* m, buffer_handle_t b, int64_t type, uint64_t* value) {
    return decodeStandardInteger(standard(m, b, type), type, value);
}

int32_t requestedFormat(const AIMapper* m, buffer_handle_t b) {
    std::vector<uint8_t> v = standard(m, b, kPixelFormatRequested);
    MetadataReader r(v.data(), v.size());
    int32_t format = -1;
    if (v.size() < 4 || !r.standardHeader(kPixelFormatRequested)) return -1;
    memcpy(&format, v.data() + v.size() - 4, 4);
    return format;
}

native_handle_t* toNative(const aidl::android::hardware::common::NativeHandle& h) {
    native_handle_t* n = native_handle_create(static_cast<int>(h.fds.size()), static_cast<int>(h.ints.size()));
    for (size_t i = 0; i < h.fds.size(); ++i) n->data[i] = dup(h.fds[i].get());
    for (size_t i = 0; i < h.ints.size(); ++i) n->data[h.fds.size() + i] = h.ints[i];
    return n;
}

void runCase(const Case& c, const std::shared_ptr<allocator::IAllocator>& a, const AIMapper* m, Backend* hidl) {
    printf("-- %s: %dx%d format 0x%x usage 0x%llx\n", c.name, c.width, c.height, c.format,
           static_cast<unsigned long long>(c.usage));
    allocator::BufferDescriptorInfo info;
    const char name[] = "hyos_gralloc4_check";
    memcpy(info.name.data(), name, sizeof(name));
    info.width = c.width;
    info.height = c.height;
    info.layerCount = 1;
    info.format = static_cast<aidl::android::hardware::graphics::common::PixelFormat>(c.format);
    info.usage = static_cast<aidl::android::hardware::graphics::common::BufferUsage>(c.usage);
    allocator::AllocationResult result;
    const ndk::ScopedAStatus status = a->allocate2(info, 1, &result);
    if (!status.isOk() || result.buffers.size() != 1) {
        if (c.required) ++failures;
        printf("  %s: allocation refused (%s)\n", c.required ? "FAIL" : "info", status.getDescription().c_str());
        return;
    }
    native_handle_t* raw = toNative(result.buffers[0]);
    printf("  allocated: stride %d, %d fds, %d ints\n", result.stride, raw->numFds, raw->numInts);

    uint64_t rawWidth = 0;
    CHECK(integer(m, raw, kWidth, &rawWidth) && rawWidth == static_cast<uint64_t>(c.width),
          "raw handle: WIDTH %llu through the mapper", static_cast<unsigned long long>(rawWidth));

    buffer_handle_t b = nullptr;
    if (m->v5.importBuffer(raw, &b) != AIMAPPER_ERROR_NONE || !b) {
        CHECK(false, "import");
        native_handle_close(raw);
        native_handle_delete(raw);
        return;
    }
    uint64_t width = 0, height = 0, size = 0, stride = 0;
    CHECK(integer(m, b, kWidth, &width) && integer(m, b, kHeight, &height) &&
              width == static_cast<uint64_t>(c.width) && height == static_cast<uint64_t>(c.height),
          "WIDTH x HEIGHT %llux%llu", static_cast<unsigned long long>(width), static_cast<unsigned long long>(height));
    const int32_t format = requestedFormat(m, b);
    CHECK(format == c.format, "PIXEL_FORMAT_REQUESTED 0x%x", format);
    const bool hasStride = integer(m, b, kStride, &stride);
    if (c.format == 0x21 || c.format == 0x22 || c.format == 0x105)
        printf("  info: STRIDE %s%llu, AllocationResult stride %d\n", hasStride ? "" : "unsupported ",
               static_cast<unsigned long long>(stride), result.stride);
    else
        CHECK(hasStride && stride == static_cast<uint64_t>(result.stride), "STRIDE %llu = AllocationResult %d",
              static_cast<unsigned long long>(stride), result.stride);

    std::vector<uint8_t> planesBytes = standard(m, b, kPlaneLayouts);
    std::vector<PlaneLayout> planes;
    CHECK(decodePlaneLayouts(planesBytes, &planes) && !planes.empty(), "PLANE_LAYOUTS decoded: %zu plane(s)",
          planes.size());
    for (size_t i = 0; i < planes.size(); ++i)
        printf("  plane %zu: offset %lld, sample %lld bits, stride %lld bytes, %lldx%lld samples, %lld bytes, "
               "subsampling %lldx%lld\n",
               i, (long long)planes[i].offsetInBytes, (long long)planes[i].sampleIncrementInBits,
               (long long)planes[i].strideInBytes, (long long)planes[i].widthInSamples,
               (long long)planes[i].heightInSamples, (long long)planes[i].totalSizeInBytes,
               (long long)planes[i].horizontalSubsampling, (long long)planes[i].verticalSubsampling);

    // Arm's mapper directly, on its own import of the same raw handle.
    buffer_handle_t direct = nullptr;
    if (hidl && hidl->importBuffer(raw, &direct) == kNone && direct) {
        std::vector<uint8_t> armPlanes, armSize;
        hidl->get(direct, {kStandardName, kPlaneLayouts}, &armPlanes);
        CHECK(!armPlanes.empty() && armPlanes == planesBytes, "PLANE_LAYOUTS identical to Arm's mapper (%zu bytes)",
              armPlanes.size());
        uint64_t armAllocation = 0;
        hidl->get(direct, {kStandardName, kAllocationSize}, &armSize);
        decodeStandardInteger(armSize, kAllocationSize, &armAllocation);
        const off_t dmabuf = lseek(raw->data[0], 0, SEEK_END);
        CHECK(integer(m, b, kAllocationSize, &size) && size <= armAllocation && (dmabuf <= 0 || size <= (uint64_t)dmabuf),
              "ALLOCATION_SIZE %llu (Arm %llu, DMA-BUF in data[0] %lld)", static_cast<unsigned long long>(size),
              static_cast<unsigned long long>(armAllocation), static_cast<long long>(dmabuf));
        hidl->freeBuffer(direct);
    } else {
        CHECK(false, "Arm's mapper imports the raw handle");
    }

    if ((c.usage & 0xf0) && !planes.empty()) {
        void* data = nullptr;
        bool written = m->v5.lock(b, c.usage & 0xff, ARect{0, 0, 0, 0}, -1, &data) == AIMAPPER_ERROR_NONE && data;
        int fence = -1;
        if (written) {
            for (size_t i = 0; i < planes.size(); ++i) {
                uint8_t* row = static_cast<uint8_t*>(data) + planes[i].offsetInBytes;
                for (int64_t x = 0; x < std::min<int64_t>(planes[i].strideInBytes, 256); ++x)
                    row[x] = static_cast<uint8_t>(x * 7 + i);
            }
            written = m->v5.unlock(b, &fence) == AIMAPPER_ERROR_NONE;
            if (fence >= 0) close(fence);
        }
        bool readBack = false;
        if (written && m->v5.lock(b, c.usage & 0x0f, ARect{0, 0, 0, 0}, -1, &data) == AIMAPPER_ERROR_NONE && data) {
            readBack = true;
            for (size_t i = 0; i < planes.size(); ++i) {
                const uint8_t* row = static_cast<const uint8_t*>(data) + planes[i].offsetInBytes;
                for (int64_t x = 0; x < std::min<int64_t>(planes[i].strideInBytes, 256); ++x)
                    readBack = readBack && row[x] == static_cast<uint8_t>(x * 7 + i);
            }
            m->v5.unlock(b, &fence);
            if (fence >= 0) close(fence);
        }
        CHECK(written && readBack, "CPU write of row 0 of every plane read back");
    }
    CHECK(m->v5.freeBuffer(b) == AIMAPPER_ERROR_NONE, "free");
    native_handle_close(raw);
    native_handle_delete(raw);
}

}  // namespace

int main() {
    const char* instance = "android.hardware.graphics.allocator.IAllocator/default";
    if (!AServiceManager_isDeclared(instance)) {
        printf("FAIL: %s is not declared in the VINTF manifest\n", instance);
        return 1;
    }
    auto a = allocator::IAllocator::fromBinder(ndk::SpAIBinder(AServiceManager_waitForService(instance)));
    std::string suffix;
    if (!a || !a->getIMapperLibrarySuffix(&suffix).isOk()) {
        printf("FAIL: no AIDL allocator\n");
        return 1;
    }
    const std::string library = "/vendor/lib64/hw/mapper." + suffix + ".so";
    void* so = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
    auto load = so ? reinterpret_cast<AIMapper_Error (*)(AIMapper**)>(dlsym(so, "AIMapper_loadIMapper")) : nullptr;
    AIMapper* m = nullptr;
    if (!load || load(&m) != AIMAPPER_ERROR_NONE || !m || m->version < AIMAPPER_VERSION_5) {
        printf("FAIL: %s does not load (%s)\n", library.c_str(), so ? "AIMapper_loadIMapper" : dlerror());
        return 1;
    }
    printf("AIDL allocator: mapper suffix %s, %s loaded (AIMapper version %d)\n", suffix.c_str(), library.c_str(),
           static_cast<int>(m->version));
    const char* error = nullptr;
    Backend* hidl = hidl4Backend(false, &error);
    if (!hidl) printf("info: Arm's mapper not loaded directly: %s\n", error ? error : "?");
    for (const Case& c : kCases) runCase(c, a, m, hidl);
    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
