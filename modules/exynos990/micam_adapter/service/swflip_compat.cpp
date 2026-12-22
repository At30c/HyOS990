// HyOS990: the front camera mirror of the photo on the MSCL hardware scaler.
//
// rodin's com.xiaomi.plugin.swflip (capture graphs of the front camera) mirrors the photo frame on
// the CPU: MiSwFlipPlugin::processRequest takes port 0 in and out, checks isEnabled
// (xiaomi.flip.enabled; a plain miCopyBuffer when the mirror is off), and processBuffer reads the
// device orientation (xiaomi.device.orientation) and calls
// MiSwFlipPlugin::process(MiImageBuffer* in, MiImageBuffer* out, int orientation), which returns
// nothing: with the orientation a multiple of 180 it reverses the rows (the front sensor is mounted
// sideways, so the user's left-right is the sensor's top-bottom), otherwise the columns, both
// planes, NEON byte loops over a 12 MP frame (disassembly of the rodin plugin, 22/12/2026).
// process and processBuffer are called through the plugin's PLT, so this executable, first in the
// linker's global group, replaces process (as SetTaskProfiles and the jpeg_* entry points): the
// mirror goes to the MSCL (mirrorImage, service/scaler.h; V4L2_CID_VFLIP or V4L2_CID_HFLIP), and
// rodin's own process runs when the scaler refuses the buffers or fails, or with
// /data/vendor/camera/hyos_mscl_software. The plugin builds its MiImageBuffers without the plane
// fds; the scaler finds the DMA-BUFs from the mapped addresses (src/dmabuf_find.h).
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosSwFlip"

#include <dlfcn.h>

#include <atomic>
#include <chrono>
#include <cstdint>

#include <log/log.h>

#include "../src/hwscaler.h"
#include "scaler.h"

using hyos::micam::ImageBuffer;

namespace {

using ProcessFn = void (*)(void*, ImageBuffer*, ImageBuffer*, int);
constexpr char kProcess[] = "_ZN14MiSwFlipPlugin7processEPN7mialgo213MiImageBufferES2_i";
constexpr char kPlugin[] = "com.xiaomi.plugin.swflip.so";

// rodin's own process: in the plugin (loaded, since it calls here), by its soname, else by the
// library holding the caller's return address. dlsym on the plugin's handle looks in the plugin
// first, so it finds the plugin's definition, not this one.
ProcessFn original(const void* caller) {
    static std::atomic<ProcessFn> found{nullptr};
    ProcessFn fn = found.load();
    if (fn != nullptr) return fn;
    void* lib = dlopen(kPlugin, RTLD_NOW | RTLD_NOLOAD);
    Dl_info info;
    if (lib == nullptr && dladdr(caller, &info) != 0 && info.dli_fname != nullptr)
        lib = dlopen(info.dli_fname, RTLD_NOW | RTLD_NOLOAD);
    void* symbol = lib != nullptr ? dlsym(lib, kProcess) : nullptr;
    if (lib != nullptr) dlclose(lib);
    fn = reinterpret_cast<ProcessFn>(symbol);
    if (fn == nullptr || symbol == dlsym(RTLD_DEFAULT, kProcess)) {
        ALOGE("rodin's MiSwFlipPlugin::process not found: the photo is not mirrored");
        return nullptr;
    }
    found.store(fn);
    return fn;
}

std::atomic<int> gCalls{0};

}  // namespace

extern "C" __attribute__((visibility("default"))) void hyosSwFlipProcess(void* self, ImageBuffer* in, ImageBuffer* out,
                                                                         int orientation) __asm__(
        "_ZN14MiSwFlipPlugin7processEPN7mialgo213MiImageBufferES2_i");

void hyosSwFlipProcess(void* self, ImageBuffer* in, ImageBuffer* out, int orientation) {
    const bool horizontal = orientation % 180 != 0;
    const auto start = std::chrono::steady_clock::now();
    const bool hardware = !hyos::mscl::softwareForced() && hyos::micam::mirrorImage(in, out, horizontal);
    if (!hardware) {
        if (ProcessFn fn = original(__builtin_return_address(0))) fn(self, in, out, orientation);
    }
    const long us = static_cast<long>(
            std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
    if (gCalls++ < 8 || !hardware) {
        ALOGI("%ux%u (fmt %#x, stride %u) orientation %d: %s mirror %s in %ld us", in ? in->width : 0,
              in ? in->height : 0, in ? in->format : 0, in ? in->stride : 0, orientation,
              horizontal ? "left-right" : "top-bottom", hardware ? "on the MSCL" : "on the CPU (rodin's swflip)", us);
    }
}
