// HyOS990: camera provider service for the Xiaomi MIVI camera framework (replaces rodin's MediaTek
// camerahalserver main, which also registers the MTK side services). It creates the MIVI AIDL
// provider (libmicamera_aidl_provider.so, which brings up libmicamera_hal_core and our
// libmicamera_adapter.so) and registers it as ICameraProvider/internal/0. The core registers
// IBGService/default by itself. When the vendor has libhyos_secure_camera.so (modules/exynos990/seccam),
// it then registers ICameraProvider/internal/1 for the Samsung secure face camera, served straight from
// the Samsung module this process already loaded. By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamService"

#include <dlfcn.h>

#include <csignal>
#include <cstdlib>
#include <memory>
#include <string>

#include <android/binder_interface_utils.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>
#include <sys/prctl.h>
#include <unistd.h>

namespace micam {
// libmicamera_aidl_provider.so; returns the provider as std::shared_ptr<ICameraProvider>, whose
// first base is ndk::ICInterface (asBinder at vtable slot 2, as rodin's main calls it).
struct AidlCameraProviderIntf {
    static std::shared_ptr<ndk::ICInterface> CreateProvider(const std::string& name);
};
}  // namespace micam

// Usage: hyos_micam_service [--instance NAME] [--no-register SECONDS]
// --no-register only creates the provider (loading the MIVI stack and starting the core), keeps
// the process alive for SECONDS so the start-up can be logged, and exits: the device load test
// of the adapter (scripts/micam_test_kit.sh), which needs no VINTF entry.
int main(int argc, char** argv) {
    std::string instance = "internal/0";
    int probeSeconds = -1;
    if (argc % 2 == 0) {
        ALOGE("option %s needs a value", argv[argc - 1]);
        return 2;
    }
    for (int i = 1; i + 1 < argc; i += 2) {
        std::string option = argv[i];
        if (option == "--instance") {
            instance = argv[i + 1];
        } else if (option == "--no-register") {
            probeSeconds = atoi(argv[i + 1]);
        } else {
            ALOGE("unknown option %s", option.c_str());
            return 2;
        }
    }
    signal(SIGPIPE, SIG_IGN);
    prctl(PR_SET_NAME, "camerahalserver", 0, 0, 0);
    // Same pool size as rodin's camerahalserver.
    ABinderProcess_setThreadPoolMaxThreadCount(16);
    ABinderProcess_startThreadPool();

    std::shared_ptr<ndk::ICInterface> provider = micam::AidlCameraProviderIntf::CreateProvider(instance);
    if (!provider) {
        ALOGE("CreateProvider(%s) failed", instance.c_str());
        return 1;
    }
    if (probeSeconds >= 0) {
        ALOGI("provider %s created; not registered, exiting in %d s", instance.c_str(), probeSeconds);
        sleep(probeSeconds);
        // _exit: the MIVI core threads keep running, and static destructors under them abort
        // (FORTIFY: pthread_mutex_lock called on a destroyed mutex).
        _exit(0);
    }
    const std::string name = std::string("android.hardware.camera.provider.ICameraProvider/") + instance;
    binder_exception_t status = AServiceManager_addService(provider->asBinder().get(), name.c_str());
    if (status != EX_NONE) {
        ALOGE("addService(%s) failed: %d", name.c_str(), status);
        return 1;
    }
    ALOGI("%s registered", name.c_str());
    if (instance == "internal/0") {
        if (void* seccam = dlopen("libhyos_secure_camera.so", RTLD_NOW)) {
            auto start = reinterpret_cast<int (*)()>(dlsym(seccam, "hyos_secure_camera_start"));
            ALOGI("secure camera provider: %d", start != nullptr ? start() : -1);
        } else {
            ALOGI("no secure camera provider (%s)", dlerror());
        }
    }
    ABinderProcess_joinThreadPool();
    return 0;
}
