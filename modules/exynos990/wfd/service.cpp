// HyOS990 Wi-Fi Display source session service: registers the four
// vendor.qti.hardware.wifidisplaysession_aidl V1 instances. By At30c, GPL-3.0-or-later.
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <dlfcn.h>

#include <cstdlib>
#include <cstring>

#include "Log.h"
#include "Session.h"
#include "Tracks.h"

using namespace hyos::wfd;

template <typename T>
static bool publish(const std::shared_ptr<T>& service) {
    const std::string instance = std::string() + T::descriptor + "/default";
    // One binder for the downgrade and the registration: asBinder() keeps only a weak reference.
    ndk::SpAIBinder binder = service->asBinder();
    // Test kit (HYOS_WFD_KIT=1, run from su outside /vendor): the instances are not in the VINTF
    // manifest, so they are registered with system stability, which servicemanager accepts and the
    // system_ext wfdservice64 can still call. Never set by the init service.
    if (getenv("HYOS_WFD_KIT")) {
        using Downgrade = void (*)(AIBinder*);
        auto downgrade = reinterpret_cast<Downgrade>(
                dlsym(RTLD_DEFAULT, "AIBinder_forceDowngradeToSystemStability"));
        if (!downgrade) {
            ALOGE("kit: AIBinder_forceDowngradeToSystemStability missing");
            return false;
        }
        downgrade(binder.get());
    }
    binder_status_t status = AServiceManager_addService(binder.get(), instance.c_str());
    if (status != STATUS_OK) {
        ALOGE("addService %s failed: %d", instance.c_str(), status);
        return false;
    }
    return true;
}

namespace hyos::wfd {
int encoderSelfTest(const char* path, int frames);
}

int main(int argc, char** argv) {
    if (argc >= 3 && !strcmp(argv[1], "--enc-test"))
        return hyos::wfd::encoderSelfTest(argv[2], argc >= 4 ? atoi(argv[3]) : 90);
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    ABinderProcess_startThreadPool();
    bool ok = publish(ndk::SharedRefBase::make<Session>()) &&
              publish(ndk::SharedRefBase::make<VideoTrack>()) &&
              publish(ndk::SharedRefBase::make<AudioTrack>()) &&
              publish(ndk::SharedRefBase::make<ImageTrack>());
    if (!ok) return EXIT_FAILURE;
    ALOGI("HyOS990 Wi-Fi Display session service ready");
    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;
}
