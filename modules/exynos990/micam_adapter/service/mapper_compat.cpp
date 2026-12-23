// HyOS990: what the MIVI core and engine need from the buffer mapper, kept in the service so it does
// not depend on the vendor's mapper.
//
// rodin's libmicamera_hal_core and libcom.xiaomi.grallocutils (the engine's GrallocUtils) query
// buffers through libui's GraphicBufferMapper: getAllocationSize before mmap(handle->data[0]),
// getWidth/getHeight, getPlaneLayouts and lock/unlock, often on raw handles the framework handed
// (fds duplicated by libmicamera_aidl_device, never imported). The compat Stable-C mapper of the
// LineageOS vendor before 19/12/2026 (vendor/AIDL graphics) was taught to answer them
// (docs/aidl-graphics.md). The LineageOS 24.0 vendor of 19/12/2026 has the HIDL allocator and mapper
// 4.0 (Arm mali_gralloc) instead, whose mapper refuses any buffer it did not import (BAD_BUFFER), and
// whose ALLOCATION_SIZE of a multi-buffer image is not the size of data[0]. So these entry points
// are defined here and exported by the executable, which comes first in the linker's global group
// (like SetTaskProfiles), and every MIVI library binds to them:
// - getAllocationSize: the size of the DMA-BUF in data[0], the only buffer the engine maps (the
//   whole image for one-buffer formats; the luma of Exynos NV12M, 0x105, the recording stream of
//   src/record_format.cpp). Such an NV12M buffer also leaves a duplicate of its chroma DMA-BUF here,
//   under the luma DMA-BUF's name, for the scaler (hyos_mapper_nv12m_chroma).
// - getWidth, getHeight, getPlaneLayouts, lock and unlock: libui's own answer; when the mapper refuses
//   the handle, the same call on a temporary import of it (kept from lock to unlock).
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamService"

#include <dlfcn.h>
#include <fcntl.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <cutils/native_handle.h>
#include <log/log.h>

namespace {

using Status = int32_t;  // android::status_t
constexpr Status kOk = 0;

#define MAPPER "_ZN7android19GraphicBufferMapper"
constexpr char kAllocationSize[] = MAPPER "17getAllocationSizeEPK13native_handlePm";
constexpr char kWidth[] = MAPPER "8getWidthEPK13native_handlePm";
constexpr char kHeight[] = MAPPER "9getHeightEPK13native_handlePm";
constexpr char kPlaneLayouts[] = MAPPER "15getPlaneLayoutsEPK13native_handlePNSt3__16vectorIN4aidl7android8hardware8graphics6common11PlaneLayoutENS4_9allocatorISB_EEEE";
constexpr char kLock[] = MAPPER "4lockEPK13native_handlejRKNS_4RectEPPv";
constexpr char kUnlock[] = MAPPER "6unlockEPK13native_handlePNS_4base14unique_fd_implINS4_13DefaultCloserEEE";
constexpr char kImport[] = MAPPER "22importBufferNoValidateEPK13native_handlePS3_";
constexpr char kFree[] = MAPPER "10freeBufferEPK13native_handle";

using U64Query = Status (*)(void*, const native_handle_t*, uint64_t*);
using PtrQuery = Status (*)(void*, const native_handle_t*, void*);
using LockFn = Status (*)(void*, const native_handle_t*, uint32_t, const void*, void**);
using ImportFn = Status (*)(void*, const native_handle_t*, const native_handle_t**);
using FreeFn = Status (*)(void*, const native_handle_t*);

// libui's definition of an entry point this file replaces (the next one after the executable).
template <typename Fn>
Fn original(const char* symbol) {
    void* found = dlsym(RTLD_NEXT, symbol);
    if (found == nullptr) ALOGE("mapper compat: %s not found in libui", symbol);
    return reinterpret_cast<Fn>(found);
}

#define ORIGINAL(type, symbol)                               \
    ([]() -> type {                                          \
        static const type fn = original<type>(symbol);       \
        return fn;                                           \
    }())

void noteFallback(const char* what, Status status, const native_handle_t* handle) {
    static std::atomic<int> logged{0};
    if (logged++ < 12) {
        ALOGI("mapper compat: %s refused (%d) a handle with %d fds, %d ints: retried on a temporary import", what,
              status, handle ? handle->numFds : -1, handle ? handle->numInts : -1);
    }
}

// Runs `call` on the handle; if libui refuses it, on a temporary import of it.
template <typename Call>
Status withImport(void* self, const native_handle_t* handle, const char* what, Call call) {
    Status status = call(handle);
    if (status == kOk || handle == nullptr) return status;
    ImportFn import = ORIGINAL(ImportFn, kImport);
    FreeFn release = ORIGINAL(FreeFn, kFree);
    const native_handle_t* imported = nullptr;
    if (import == nullptr || release == nullptr || import(self, handle, &imported) != kOk || imported == nullptr) {
        return status;
    }
    noteFallback(what, status, handle);
    status = call(imported);
    release(self, imported);
    return status;
}

int64_t fdBytes(int fd) {
    if (fd < 0) return -1;
    const off_t size = lseek(fd, 0, SEEK_END);
    return size > 0 ? static_cast<int64_t>(size) : -1;
}

std::string fdName(int fd) {
    char path[32], name[128];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    const ssize_t length = readlink(path, name, sizeof(name) - 1);
    return length > 0 ? std::string(name, static_cast<size_t>(length)) : std::string();
}

// Chroma DMA-BUFs of Exynos NV12M images (0x105: luma fd, chroma fd, then the metadata fd), under the
// luma DMA-BUF's name as /proc/self/maps and /proc/self/fd show it ("anon_inode:dmabuf_ion-N").
struct Chroma {
    std::string name;
    int fd;
    uint64_t bytes;
};
std::mutex gChromaLock;
std::vector<Chroma> gChroma;  // most recent last, at most kChromaBuffers
constexpr size_t kChromaBuffers = 16;
constexpr int64_t kMetadataBytes = 4096;

void rememberChroma(const native_handle_t* handle, int64_t luma) {
    if (handle->numFds < 3) return;
    const int64_t chroma = fdBytes(handle->data[1]);
    // The second buffer is a chroma plane, not the 4 KiB metadata of a one-buffer image.
    if (chroma <= kMetadataBytes || chroma > luma) return;
    std::string name = fdName(handle->data[0]);
    if (name.empty()) return;
    std::lock_guard guard(gChromaLock);
    for (const Chroma& known : gChroma) {
        if (known.name == name) return;
    }
    const int fd = fcntl(handle->data[1], F_DUPFD_CLOEXEC, 0);
    if (fd < 0) return;
    if (gChroma.size() >= kChromaBuffers) {
        close(gChroma.front().fd);
        gChroma.erase(gChroma.begin());
    }
    gChroma.push_back({std::move(name), fd, static_cast<uint64_t>(chroma)});
}

std::mutex gLockedLock;
std::unordered_map<const native_handle_t*, const native_handle_t*> gLocked;  // raw -> temporary import

}  // namespace

// The chroma DMA-BUF of an Exynos NV12M image whose luma DMA-BUF is named `name`, sized by
// getAllocationSize in this process. On success 1, a new duplicate fd (the caller closes it), its
// size and 0 as the stride (not known here; the scaler takes the luma's); 0 for any other buffer.
// The same entry point the compat Stable-C mapper exported (service/scaler.cpp).
extern "C" __attribute__((visibility("default"))) int hyos_mapper_nv12m_chroma(const char* name, int* fd,
                                                                                uint64_t* bytes,
                                                                                uint32_t* stride) {
    if (name == nullptr || fd == nullptr || bytes == nullptr || stride == nullptr) return 0;
    std::lock_guard guard(gChromaLock);
    for (const Chroma& known : gChroma) {
        if (known.name != name) continue;
        *fd = fcntl(known.fd, F_DUPFD_CLOEXEC, 0);
        if (*fd < 0) return 0;
        *bytes = known.bytes;
        *stride = 0;
        return 1;
    }
    return 0;
}

extern "C" {

__attribute__((visibility("default"))) Status hyosGetAllocationSize(void* self, const native_handle_t* handle,
                                                                    uint64_t* size) __asm__(
        "_ZN7android19GraphicBufferMapper17getAllocationSizeEPK13native_handlePm");
Status hyosGetAllocationSize(void* self, const native_handle_t* handle, uint64_t* size) {
    if (handle != nullptr && size != nullptr && handle->numFds >= 1) {
        const int64_t bytes = fdBytes(handle->data[0]);
        if (bytes > 0) {
            static std::atomic<int> logged{0};
            if (logged++ < 8) {
                uint64_t mapper = 0;
                U64Query fn = ORIGINAL(U64Query, kAllocationSize);
                const Status status = fn ? fn(self, handle, &mapper) : -1;
                ALOGI("mapper compat: allocation size %lld (fd 0 of %d fds; the mapper said %llu, status %d)",
                      static_cast<long long>(bytes), handle->numFds, static_cast<unsigned long long>(mapper), status);
            }
            rememberChroma(handle, bytes);
            *size = static_cast<uint64_t>(bytes);
            return kOk;
        }
    }
    U64Query fn = ORIGINAL(U64Query, kAllocationSize);
    return fn ? fn(self, handle, size) : -1;
}

__attribute__((visibility("default"))) Status hyosGetWidth(void* self, const native_handle_t* handle,
                                                           uint64_t* width) __asm__(
        "_ZN7android19GraphicBufferMapper8getWidthEPK13native_handlePm");
Status hyosGetWidth(void* self, const native_handle_t* handle, uint64_t* width) {
    U64Query fn = ORIGINAL(U64Query, kWidth);
    if (fn == nullptr) return -1;
    return withImport(self, handle, "getWidth", [&](const native_handle_t* h) { return fn(self, h, width); });
}

__attribute__((visibility("default"))) Status hyosGetHeight(void* self, const native_handle_t* handle,
                                                            uint64_t* height) __asm__(
        "_ZN7android19GraphicBufferMapper9getHeightEPK13native_handlePm");
Status hyosGetHeight(void* self, const native_handle_t* handle, uint64_t* height) {
    U64Query fn = ORIGINAL(U64Query, kHeight);
    if (fn == nullptr) return -1;
    return withImport(self, handle, "getHeight", [&](const native_handle_t* h) { return fn(self, h, height); });
}

__attribute__((visibility("default"))) Status hyosGetPlaneLayouts(void* self, const native_handle_t* handle,
                                                                  void* layouts) __asm__(
        "_ZN7android19GraphicBufferMapper15getPlaneLayoutsEPK13native_handlePNSt3__16vectorIN4aidl7android8hardware8graphics6common11PlaneLayoutENS4_9allocatorISB_EEEE");
Status hyosGetPlaneLayouts(void* self, const native_handle_t* handle, void* layouts) {
    PtrQuery fn = ORIGINAL(PtrQuery, kPlaneLayouts);
    if (fn == nullptr) return -1;
    return withImport(self, handle, "getPlaneLayouts",
                      [&](const native_handle_t* h) { return fn(self, h, layouts); });
}

__attribute__((visibility("default"))) Status hyosLock(void* self, const native_handle_t* handle, uint32_t usage,
                                                       const void* bounds, void** vaddr) __asm__(
        "_ZN7android19GraphicBufferMapper4lockEPK13native_handlejRKNS_4RectEPPv");
Status hyosLock(void* self, const native_handle_t* handle, uint32_t usage, const void* bounds, void** vaddr) {
    LockFn fn = ORIGINAL(LockFn, kLock);
    if (fn == nullptr) return -1;
    Status status = fn(self, handle, usage, bounds, vaddr);
    if (status == kOk || handle == nullptr) return status;
    ImportFn import = ORIGINAL(ImportFn, kImport);
    FreeFn release = ORIGINAL(FreeFn, kFree);
    const native_handle_t* imported = nullptr;
    if (import == nullptr || release == nullptr || import(self, handle, &imported) != kOk || imported == nullptr) {
        return status;
    }
    noteFallback("lock", status, handle);
    status = fn(self, imported, usage, bounds, vaddr);
    if (status != kOk) {
        release(self, imported);
        return status;
    }
    std::lock_guard guard(gLockedLock);
    auto [it, inserted] = gLocked.emplace(handle, imported);
    if (!inserted) {  // locked twice without an unlock: keep the newer import
        release(self, it->second);
        it->second = imported;
    }
    static std::atomic<int> locks{0};
    if (locks++ < 40) ALOGI("mapper compat: lock %p on a temporary import, %zu held", handle, gLocked.size());
    return kOk;
}

__attribute__((visibility("default"))) Status hyosUnlock(void* self, const native_handle_t* handle,
                                                         void* fence) __asm__(
        "_ZN7android19GraphicBufferMapper6unlockEPK13native_handlePNS_4base14unique_fd_implINS4_13DefaultCloserEEE");
Status hyosUnlock(void* self, const native_handle_t* handle, void* fence) {
    PtrQuery fn = ORIGINAL(PtrQuery, kUnlock);
    if (fn == nullptr) return -1;
    const native_handle_t* imported = nullptr;
    {
        std::lock_guard guard(gLockedLock);
        auto it = gLocked.find(handle);
        if (it != gLocked.end()) {
            imported = it->second;
            gLocked.erase(it);
            static std::atomic<int> unlocks{0};
            if (unlocks++ < 40) ALOGI("mapper compat: unlock %p, %zu held", handle, gLocked.size());
        }
    }
    if (imported == nullptr) return fn(self, handle, fence);
    const Status status = fn(self, imported, fence);
    FreeFn release = ORIGINAL(FreeFn, kFree);
    if (release != nullptr) release(self, imported);
    return status;
}

}  // extern "C"
