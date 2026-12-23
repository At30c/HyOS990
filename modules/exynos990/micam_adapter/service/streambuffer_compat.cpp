// HyOS990: the MIVI core's copies between stream buffers of equal (or NV21-compatible) formats, by
// the buffers' own layouts and the chroma order each reader expects.
//
// rodin's mihal::StreamBufferWraper::copyFromIdenticalFormat(const StreamBufferWraper& other,
// shared_ptr<MiMetadata>) (libmicamera_hal_core.so, disassembly of 23/12/2026) fills this buffer
// from `other` with one memcpy of min(size) bytes of the two fd-0 mappings, whatever their plane
// layouts and chroma orders: copyFromImpl calls it, through the core's PLT, for every preview frame
// copied into the quickview queue (NV21 0x11 to 0x11) and for the photo's quick thumbnail
// ([EarlyPic]: that queue's anchor frame, 0x11, into the app's YCbCr_420_888 stream, 0x23), which
// the app reads as U-V: the thumbnail had red and blue swapped. This executable, first in the
// linker's global group, defines the symbol (like the other *_compat.cpp entry points): for two
// semi-planar 4:2:0 frames of the same size the adapter copies each plane by its layout, V-U for
// 0x11 and U-V for 0x23 (hyos_micam_yuv_copy, src/yuv_copy.cpp: MSCL or CPU); anything else, and any
// failure, goes to rodin's function. StreamBufferWraper, the fields used (from the same
// disassembly): +64 the buffer status (0: OK; rodin's function handles any other), +68 the acquire
// fence, +112 the mihal::ImageBuffer. The ImageBuffer getters and waitAndCloseAcquireFence are the
// core's exported functions; the shared_ptr argument is passed through untouched (the caller owns it).
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMiCopy"

#include <dlfcn.h>

#include <atomic>
#include <cstdint>

#include <cutils/native_handle.h>
#include <log/log.h>

namespace {

constexpr char kCore[] = "libmicamera_hal_core.so";
constexpr char kCopy[] =
        "_ZN5mihal18StreamBufferWraper23copyFromIdenticalFormatERKS0_NSt3__110shared_ptrI10MiMetadataEE";

// The shared_ptr<MiMetadata> argument: a non-trivial object passed by value is the address of the
// caller's copy (AAPCS64 with the Itanium C++ ABI), forwarded as it is.
using CopyFn = void (*)(void* self, const void* other, void* metadata);
using HandleFn = const native_handle_t* (*)(const void* image);
using IntFn = uint32_t (*)(const void* image);
using FenceFn = void (*)(void* self);
using YuvCopyFn = int (*)(const native_handle_t*, const native_handle_t*, uint32_t, uint32_t, int, int);

struct Core {
    CopyFn copy = nullptr;
    HandleFn handle = nullptr;
    IntFn format = nullptr, width = nullptr, height = nullptr;
    FenceFn fence = nullptr;
    YuvCopyFn yuvCopy = nullptr;
};

const Core& core() {
    static const Core c = [] {
        Core r;
        void* lib = dlopen(kCore, RTLD_NOW | RTLD_NOLOAD);
        if (lib == nullptr) {
            ALOGE("%s not loaded: the core's copies stay unchanged", kCore);
            return r;
        }
        void* copy = dlsym(lib, kCopy);
        if (copy != nullptr && copy != dlsym(RTLD_DEFAULT, kCopy)) r.copy = reinterpret_cast<CopyFn>(copy);
        r.handle = reinterpret_cast<HandleFn>(dlsym(lib, "_ZNK5mihal11ImageBuffer9getHandleEv"));
        r.format = reinterpret_cast<IntFn>(dlsym(lib, "_ZNK5mihal11ImageBuffer9getFormatEv"));
        r.width = reinterpret_cast<IntFn>(dlsym(lib, "_ZNK5mihal11ImageBuffer8getWidthEv"));
        r.height = reinterpret_cast<IntFn>(dlsym(lib, "_ZNK5mihal11ImageBuffer9getHeightEv"));
        r.fence = reinterpret_cast<FenceFn>(dlsym(lib, "_ZN5mihal18StreamBufferWraper24waitAndCloseAcquireFenceEv"));
        dlclose(lib);
        void* adapter = dlopen("libmicamera_adapter.so", RTLD_NOW | RTLD_NOLOAD);
        if (adapter != nullptr) {
            r.yuvCopy = reinterpret_cast<YuvCopyFn>(dlsym(adapter, "hyos_micam_yuv_copy"));
            dlclose(adapter);
        }
        if (r.copy == nullptr) ALOGE("rodin's copyFromIdenticalFormat not found: the copy is not made");
        if (!r.handle || !r.format || !r.width || !r.height || !r.fence || !r.yuvCopy)
            ALOGE("core or adapter entry points missing: every copy goes to rodin's function");
        return r;
    }();
    return c;
}

constexpr uint32_t kNv21 = 0x11, kYcbcr420 = 0x23;

bool semiPlanar(uint32_t format) { return format == kNv21 || format == kYcbcr420; }

// The chroma order the readers of a format expect: NV21 is V-U; YCbCr_420_888 is U-V for the
// Xiaomi stack (the app and the rodin plugins, as for the photo frames: src/gralloc.h swapChroma).
int vuOrder(uint32_t format) { return format == kNv21 ? 1 : 0; }

}  // namespace

extern "C" __attribute__((visibility("default"))) void hyosCopyFromIdenticalFormat(void* self, const void* other,
                                                                                   void* metadata) __asm__(
        "_ZN5mihal18StreamBufferWraper23copyFromIdenticalFormatERKS0_NSt3__110shared_ptrI10MiMetadataEE");

void hyosCopyFromIdenticalFormat(void* self, const void* other, void* metadata) {
    const Core& c = core();
    auto field = [](const void* wraper, int offset) {
        return reinterpret_cast<const uint8_t*>(wraper) + offset;
    };
    if (c.handle && c.format && c.width && c.height && c.fence && c.yuvCopy && self != nullptr && other != nullptr &&
        *reinterpret_cast<const int32_t*>(field(other, 64)) == 0) {
        const void* to = *reinterpret_cast<void* const*>(field(self, 112));
        const void* from = *reinterpret_cast<void* const*>(field(other, 112));
        if (to != nullptr && from != nullptr) {
            const uint32_t toFormat = c.format(to), fromFormat = c.format(from);
            const uint32_t w = c.width(to), h = c.height(to);
            const native_handle_t* toHandle = c.handle(to);
            const native_handle_t* fromHandle = c.handle(from);
            if (semiPlanar(toFormat) && semiPlanar(fromFormat) && c.width(from) == w && c.height(from) == h &&
                toHandle != nullptr && fromHandle != nullptr) {
                c.fence(self);  // the destination's acquire fence, as rodin's function waits for it
                const bool copied = c.yuvCopy(fromHandle, toHandle, w, h, vuOrder(fromFormat), vuOrder(toFormat)) == 0;
                static std::atomic<int> logged{0};
                if (toFormat != fromFormat && logged++ < 4)
                    ALOGI("%ux%u %#x -> %#x (the quick thumbnail): %s", w, h, fromFormat, toFormat,
                          copied ? "copied by layout" : "rodin's copy");
                if (copied) return;
            }
        }
    }
    if (c.copy != nullptr) c.copy(self, other, metadata);
}
