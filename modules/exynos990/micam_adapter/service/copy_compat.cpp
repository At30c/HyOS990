// HyOS990: the copies between the photo nodes on the MSCL hardware scaler.
//
// rodin's mialgo2::PluginUtils::miCopyBuffer(MiImageBuffer* dst, MiImageBuffer* src)
// (libcom.xiaomi.pluginutils.so; disassembly of 23/12/2026) copies min(height) rows of min(stride)
// bytes per plane with memcpy: for the YUV 4:2:0 formats (0x11, 0x22, 0x23, 0x36) the luma plane and
// then the chroma rows, for RAW16/RAW10 one plane, a few MediaTek formats, and returns 0 (-1 for an
// unknown format). The capture plugins call it through their PLT when they have nothing to do
// (filter without a filter, watermark off, swflip with the mirror off, movie effect off), so every
// photo crossed the graph as several 12 MP memcpy; pluginutils calls it through its own PLT too.
// This executable, first in the linker's global group, defines the symbol (like the jpeg_* entry
// points and MiSwFlipPlugin::process): a same-size copy between two semi-planar 4:2:0 DMA-BUFs (0x23 or
// 0x11; found from the mapped addresses when the plugin hands no fds, src/dmabuf_find.h) is one MSCL
// pass, exact at 1:1 (copyImage, service/scaler.h); anything else, and any failure, goes to rodin's
// own function. /data/vendor/camera/hyos_mscl_software keeps every copy on the CPU. rodin's memcpy
// plugin is not concerned: scripts/micam_stack.sh renamed its import to hyos_micam_resize.
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMiCopy"

#include <dlfcn.h>

#include <atomic>
#include <chrono>

#include <log/log.h>

#include "../src/hwscaler.h"
#include "scaler.h"

using hyos::micam::ImageBuffer;

namespace {

using CopyFn = int (*)(ImageBuffer*, ImageBuffer*);
constexpr char kCopy[] = "_ZN7mialgo211PluginUtils12miCopyBufferEPNS_13MiImageBufferES2_";

// rodin's own miCopyBuffer: dlsym on the pluginutils handle looks in that library first.
CopyFn original() {
    static std::atomic<CopyFn> found{nullptr};
    CopyFn fn = found.load();
    if (fn != nullptr) return fn;
    void* lib = dlopen("libcom.xiaomi.pluginutils.so", RTLD_NOW | RTLD_NOLOAD);
    void* symbol = lib != nullptr ? dlsym(lib, kCopy) : nullptr;
    if (lib != nullptr) dlclose(lib);
    if (symbol == nullptr || symbol == dlsym(RTLD_DEFAULT, kCopy)) {
        ALOGE("rodin's miCopyBuffer not found: the copy is not made");
        return nullptr;
    }
    fn = reinterpret_cast<CopyFn>(symbol);
    found.store(fn);
    return fn;
}

std::atomic<int> gHardware{0}, gSoftware{0};
std::atomic<int64_t> gHardwareUs{0};

}  // namespace

extern "C" __attribute__((visibility("default"))) int hyosMiCopyBuffer(ImageBuffer* dst, ImageBuffer* src) __asm__(
        "_ZN7mialgo211PluginUtils12miCopyBufferEPNS_13MiImageBufferES2_");

int hyosMiCopyBuffer(ImageBuffer* dst, ImageBuffer* src) {
    const auto start = std::chrono::steady_clock::now();
    if (!hyos::mscl::softwareForced() && hyos::micam::copyImage(src, dst)) {
        const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - start).count();
        const int64_t total = gHardwareUs += us;
        const int n = ++gHardware;
        if (n <= 4 || n % 50 == 0)
            ALOGI("%ux%u (fmt %#x) copied on the MSCL in %lld us (%d so far, %lld us on average)", src->width,
                  src->height, src->format, static_cast<long long>(us), n, static_cast<long long>(total / n));
        return 0;
    }
    const int n = ++gSoftware;
    if (n <= 8 && src != nullptr && dst != nullptr)
        ALOGI("%ux%u (fmt %#x, stride %u) -> %ux%u (fmt %#x): rodin's CPU copy", src->width, src->height, src->format,
              src->stride, dst->width, dst->height, dst->format);
    CopyFn fn = original();
    return fn != nullptr ? fn(dst, src) : -1;
}
