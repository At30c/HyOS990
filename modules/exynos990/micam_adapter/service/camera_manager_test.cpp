// HyOS990 device test only (not in the port): interposes mihal::CameraManager::getCameraDevice(int)
// of rodin's libmicamera_hal_core. The executable is first in the linker's global group and the
// core calls it through its PLT, so this definition wins. A capture aborted in
// ZSLProcessor::buildInitialZSLContext with "map::at: key not found" (05/12/2026): the camera id
// of the photographer's configuration is not a known camera. This wrapper logs every id the core
// asks for and, when the real call throws, logs it and answers for camera 0 instead, so the
// capture can go on while the id's origin is found. By At30c, GPL-3.0-or-later.
#include <dlfcn.h>

#include <atomic>

#include <log/log.h>

namespace {

using GetCameraDevice = const void* (*)(const void* self, int id);

constexpr char kSymbol[] = "_ZNK5mihal13CameraManager15getCameraDeviceEi";
constexpr char kTag[] = "HyosMicamCamMgr";

GetCameraDevice real() {
    static const GetCameraDevice fn =
            reinterpret_cast<GetCameraDevice>(dlsym(RTLD_NEXT, kSymbol));
    return fn;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) const void* hyos_get_camera_device(
        const void* self, int id) __asm__("_ZNK5mihal13CameraManager15getCameraDeviceEi");

extern "C" const void* hyos_get_camera_device(const void* self, int id) {
    GetCameraDevice fn = real();
    if (fn == nullptr) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "no real getCameraDevice");
        return nullptr;
    }
    static std::atomic<int> seen[8] = {};
    if (id >= 0 && id < 8 && seen[id]++ == 0) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "getCameraDevice(%d) first call", id);
    }
    try {
        return fn(self, id);
    } catch (...) {
        __android_log_print(ANDROID_LOG_WARN, kTag,
                            "getCameraDevice(%d): unknown camera; answering for camera 0", id);
        return fn(self, 0);
    }
}
