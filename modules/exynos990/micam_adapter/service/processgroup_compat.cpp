// HyOS990: the libprocessgroup entry point that rodin's MIVI libraries expect from the vendor.
//
// rodin's libcameraopt.so calls the unmangled SetTaskProfiles(int tid, const
// std::vector<std::string>& profiles, bool use_fd_cache), which only the MediaTek vendor
// libprocessgroup exports (a wrapper over TaskProfiles::SetTaskProfiles). The LineageOS vendor
// libprocessgroup exports the AOSP form only: SetTaskProfiles(int, std::span<const
// std::string_view>, bool). This definition lives in the service executable and is exported
// dynamically: the main executable is in the global group of the linker, so it satisfies
// libcameraopt and any MIVI library loaded later. By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamService"

#include <dlfcn.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <log/log.h>

namespace {

// std::span<const std::string_view> (dynamic extent) of libc++: a pointer and a size, passed in
// two registers like this struct.
struct ViewSpan {
    const std::string_view* data;
    size_t size;
};
using AospSetTaskProfiles = bool (*)(int, ViewSpan, bool);

constexpr char kAospSymbol[] =
        "_Z15SetTaskProfilesiNSt3__14spanIKNS_17basic_string_viewIcNS_11char_traitsIcEEEE"
        "Lm18446744073709551615EEEb";

AospSetTaskProfiles aospSetTaskProfiles() {
    static const auto fn = [] {
        auto found = reinterpret_cast<AospSetTaskProfiles>(dlsym(RTLD_DEFAULT, kAospSymbol));
        if (found == nullptr) ALOGE("SetTaskProfiles: libprocessgroup has no span entry point");
        return found;
    }();
    return fn;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) bool SetTaskProfiles(
        int tid, const std::vector<std::string>& profiles, bool use_fd_cache) {
    AospSetTaskProfiles fn = aospSetTaskProfiles();
    if (fn == nullptr) return false;
    std::vector<std::string_view> views(profiles.begin(), profiles.end());
    return fn(tid, ViewSpan{views.data(), views.size()}, use_fd_cache);
}

// mialgo2::MiaPlatformInfo::getInstance()::instance of rodin's libmialgoengine: { 1, 1, fd index }.
// The engine maps a buffer through handle->data[fd index]; the MediaTek build sets 1 (the image
// fd of the MTK gralloc handle), while the Exynos gralloc handle keeps the image in data[0] and a
// 4096-byte metadata buffer in data[1] (04/12/2026: every preview buffer mmap failed, EINVAL).
// The static and its guard are defined here, already initialized, and exported: the executable
// is first in the linker's global group, so every library binds to these and no initializer runs.
extern "C" {
__attribute__((visibility("default"), used)) int32_t gMiaPlatformInfo[3] __asm__(
        "_ZZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance") = {1, 1, 0};
__attribute__((visibility("default"), used)) uint64_t gMiaPlatformInfoGuard __asm__(
        "_ZGVZN7mialgo215MiaPlatformInfo11getInstanceEvE8instance") = 1;
}
