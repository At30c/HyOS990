// HyOS990: buffer import for the Samsung camera HAL: on the vendor gralloc module when there is one,
// otherwise through libui's GraphicBufferMapper.
//
// The MIVI AIDL device hands the adapter raw handles (fds duplicated from the framework's
// buffers); a camera3 HAL takes imported ones. The import is what the passthrough HIDL mapper
// does over gralloc1: native_handle_clone + retain, and release (+ close/delete unless the
// module declares RELEASE_IMPLY_DELETE) on free. gralloc0 modules use registerBuffer.
// libui is not used: the service runs rodin's libui (the GraphicBuffer layout of the MIVI core),
// whose mapper choice rejected the framework's handles (04/12/2026, importBuffer error 2 on every
// buffer, black preview), while the gralloc module accepts both its own and the AIDL
// allocator's handles.
// The LineageOS 24.0 vendor of 19/12/2026 has no Exynos gralloc module: allocator and mapper HIDL 4.0
// (Arm mali_gralloc), plus AOSP's framebuffer gralloc0 (gralloc.default.so, which hw_get_module
// falls back to and which refuses every handle it did not allocate: importBuffer -22 on every buffer,
// dead preview on 0.4.1, 23/12/2026), so that module is skipped. There the import goes through the
// process's GraphicBufferMapper (rodin's libui in
// hyos_micam_service, which then uses the mapper 4.0, the one the Samsung HAL and the LineageOS
// provider use too): importBufferNoValidate and freeBuffer on the libui singleton, taken from its
// exported sLock/sInstance as Singleton<GraphicBufferMapper>::getInstance() does (the core does the
// same). By At30c, GPL-3.0-or-later.
#include "gralloc.h"
#include "hwscaler.h"

#include <cstddef>

#include <cutils/native_handle.h>
#include <hardware/gralloc.h>
#include <hardware/gralloc1.h>
#include <hardware/hardware.h>

#include <dirent.h>
#include <dlfcn.h>
#include <linux/dma-buf.h>
#include <pthread.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/uio.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <utility>

#include "log.h"
// Only this header of the graphics module (its include directory also carries HAL headers that would
// shadow the camera build's own).
#include "../../graphics_aidl/include/android/hardware/graphics/mapper/IMapper.h"

namespace {

// The vendor's Stable-C mapper (/vendor/lib64/hw/mapper.<suffix>.so, the IMapper the AIDL allocator
// names; on the gralloc 4 vendor our exynos990_compat over Arm's mapper 4.0). Preferred over libui
// on a vendor without an Exynos gralloc module: on 0.4.1 (23/12/2026) the adapter could not reach
// rodin's GraphicBufferMapper through dlsym(RTLD_DEFAULT) although the service links it, and that
// mapper would end in this same library anyway.
AIMapper* stableCMapper() {
    DIR* dir = opendir("/vendor/lib64/hw");
    if (dir == nullptr) return nullptr;
    AIMapper* found = nullptr;
    while (dirent* e = readdir(dir)) {
        const size_t n = strlen(e->d_name);
        if (n <= 10 || strncmp(e->d_name, "mapper.", 7) != 0 || strcmp(e->d_name + n - 3, ".so") != 0) continue;
        char path[300];
        snprintf(path, sizeof(path), "/vendor/lib64/hw/%s", e->d_name);
        void* lib = dlopen(path, RTLD_NOW | RTLD_LOCAL);
        if (lib == nullptr) {
            ALOGW("gralloc: %s does not load: %s", path, dlerror());
            continue;
        }
        auto load = reinterpret_cast<AIMapper_Error (*)(AIMapper**)>(dlsym(lib, "AIMapper_loadIMapper"));
        AIMapper* mapper = nullptr;
        if (load != nullptr && load(&mapper) == AIMAPPER_ERROR_NONE && mapper != nullptr &&
            mapper->version >= AIMAPPER_VERSION_5) {
            ALOGI("gralloc: Stable-C mapper %s (version %d)", path, static_cast<int>(mapper->version));
            found = mapper;
            break;
        }
        ALOGW("gralloc: %s has no usable AIMapper", path);
        dlclose(lib);
    }
    closedir(dir);
    return found;
}

// libui's GraphicBufferMapper, for vendors without a gralloc module.
struct LibuiMapper {
    void* self = nullptr;
    int (*import)(void*, const native_handle_t*, buffer_handle_t*) = nullptr;
    int (*release)(void*, buffer_handle_t) = nullptr;
};

// Bytes given to a GraphicBufferMapper this file constructs (libui's has a mapper pointer and a
// version: 16 bytes in Android 16).
constexpr size_t kMapperBytes = 256;

bool libuiMapper(LibuiMapper* m) {
    void* lib = RTLD_DEFAULT;
    // hyos_micam_service has rodin's libui as its first NEEDED; the probe loads the vendor's.
    if (dlsym(lib, "_ZN7android19GraphicBufferMapperC1Ev") == nullptr) lib = dlopen("libui.so", RTLD_NOW);
    if (lib == nullptr) {
        ALOGW("gralloc: no GraphicBufferMapper in the global group and libui.so does not load: %s", dlerror());
        return false;
    }
    auto* lock = static_cast<pthread_mutex_t*>(dlsym(lib, "_ZN7android9SingletonINS_19GraphicBufferMapperEE5sLockE"));
    auto** instance = static_cast<void**>(dlsym(lib, "_ZN7android9SingletonINS_19GraphicBufferMapperEE9sInstanceE"));
    auto construct = reinterpret_cast<void (*)(void*)>(dlsym(lib, "_ZN7android19GraphicBufferMapperC1Ev"));
    m->import = reinterpret_cast<int (*)(void*, const native_handle_t*, buffer_handle_t*)>(
            dlsym(lib, "_ZN7android19GraphicBufferMapper22importBufferNoValidateEPK13native_handlePS3_"));
    m->release = reinterpret_cast<int (*)(void*, buffer_handle_t)>(
            dlsym(lib, "_ZN7android19GraphicBufferMapper10freeBufferEPK13native_handle"));
    if (lock == nullptr || instance == nullptr || construct == nullptr || m->import == nullptr || m->release == nullptr) {
        ALOGE("gralloc: libui has no GraphicBufferMapper singleton or import entry points");
        return false;
    }
    // android::Mutex holds only its pthread_mutex_t.
    pthread_mutex_lock(lock);
    if (*instance == nullptr) {
        void* self = ::operator new(kMapperBytes);
        memset(self, 0, kMapperBytes);
        construct(self);
        *instance = self;
    }
    m->self = *instance;
    pthread_mutex_unlock(lock);
    return true;
}

struct Gralloc {
    const hw_module_t* module = nullptr;
    AIMapper* aimapper = nullptr;
    LibuiMapper libui;
    bool useLibui = false;
    gralloc1_device_t* device = nullptr;  // gralloc1
    GRALLOC1_PFN_RETAIN retain = nullptr;
    GRALLOC1_PFN_RELEASE release = nullptr;
    bool releaseImpliesDelete = false;
    bool ready = false;
};

// AOSP's framebuffer gralloc (hardware/libhardware/modules/gralloc): it registers only its own
// private_handle_t, so it cannot import a buffer of the real allocator.
bool isAospFramebufferGralloc(const hw_module_t* module) {
    return ((module->module_api_version >> 8) & 0xff) < 1 && module->name != nullptr && module->author != nullptr &&
           strcmp(module->name, "Graphics Memory Allocator Module") == 0 &&
           strcmp(module->author, "The Android Open Source Project") == 0;
}

const Gralloc& gralloc() {
    static Gralloc g;
    static std::once_flag once;
    std::call_once(once, [] {
        if (hw_get_module(GRALLOC_HARDWARE_MODULE_ID, &g.module) != 0 || g.module == nullptr ||
            isAospFramebufferGralloc(g.module)) {
            const bool skipped = g.module != nullptr;
            g.module = nullptr;
            g.aimapper = stableCMapper();
            if (g.aimapper == nullptr) g.useLibui = libuiMapper(&g.libui);
            g.ready = g.aimapper != nullptr || g.useLibui;
            ALOGI("gralloc: %s; %s", skipped ? "only AOSP's framebuffer gralloc0, skipped" : "no module",
                  g.aimapper != nullptr ? "Stable-C mapper"
                  : g.useLibui        ? "libui GraphicBufferMapper"
                                      : "no Stable-C or libui mapper either");
            return;
        }
        uint32_t major = (g.module->module_api_version >> 8) & 0xff;
        if (major < 1) {
            g.ready = reinterpret_cast<const gralloc_module_t*>(g.module)->registerBuffer != nullptr;
            ALOGI("gralloc: %s, gralloc0", g.module->name);
            return;
        }
        if (gralloc1_open(g.module, &g.device) != 0 || g.device == nullptr) {
            ALOGE("gralloc: gralloc1_open failed");
            return;
        }
        g.retain = reinterpret_cast<GRALLOC1_PFN_RETAIN>(
                g.device->getFunction(g.device, GRALLOC1_FUNCTION_RETAIN));
        g.release = reinterpret_cast<GRALLOC1_PFN_RELEASE>(
                g.device->getFunction(g.device, GRALLOC1_FUNCTION_RELEASE));
        uint32_t count = 0;
        g.device->getCapabilities(g.device, &count, nullptr);
        int32_t caps[16] = {};
        if (count > 16) count = 16;
        g.device->getCapabilities(g.device, &count, caps);
        for (uint32_t i = 0; i < count; ++i) {
            if (caps[i] == GRALLOC1_CAPABILITY_RELEASE_IMPLY_DELETE) g.releaseImpliesDelete = true;
        }
        g.ready = g.retain != nullptr && g.release != nullptr;
        ALOGI("gralloc: %s, gralloc1%s%s", g.module->name, g.ready ? "" : " without retain/release",
              g.releaseImpliesDelete ? ", release implies delete" : "");
    });
    return g;
}

// Reads memory without faulting (EFAULT instead of SIGSEGV on an unmapped address).
bool safeRead(const void* address, void* out, size_t size) {
    struct iovec local = {out, size};
    struct iovec remote = {const_cast<void*>(address), size};
    return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == static_cast<ssize_t>(size);
}

bool isHandle(const void* address) {
    int head[3];
    return safeRead(address, head, sizeof(head)) &&
           head[0] == static_cast<int>(sizeof(native_handle_t)) && head[1] >= 1 && head[1] <= 4 &&
           head[2] >= 0 && head[2] <= 64;
}

// The handle behind what the MIVI core passes: a buffer_handle_t* for its internal streams; with
// HAL buffer management (05/12/2026) another wrapper. Looks through the first words of the object
// and one more level of pointers.
const native_handle_t* findHandle(const void* object) {
    uint64_t words[8];
    if (!safeRead(object, words, sizeof(words))) return nullptr;
    for (uint64_t word : words) {
        if (word < 0x10000 || (word & 7) != 0) continue;
        if (isHandle(reinterpret_cast<const void*>(word))) {
            return reinterpret_cast<const native_handle_t*>(word);
        }
    }
    for (int i = 0; i < 8; ++i) {
        uint64_t word = words[i];
        if (word < 0x10000 || (word & 7) != 0) continue;
        uint64_t inner[8];
        if (!safeRead(reinterpret_cast<const void*>(word), inner, sizeof(inner))) continue;
        for (int j = 0; j < 8; ++j) {
            if (inner[j] < 0x10000 || (inner[j] & 7) != 0) continue;
            if (isHandle(reinterpret_cast<const void*>(inner[j]))) {
                static std::atomic<int> noted{0};
                if (noted++ < 2) ALOGI("findHandle: handle at word %d, then word %d", i, j);
                return reinterpret_cast<const native_handle_t*>(inner[j]);
            }
        }
    }
    return nullptr;
}

void dropClone(native_handle_t* clone) {
    native_handle_close(clone);
    native_handle_delete(clone);
}

}  // namespace

namespace hyos::micam {

buffer_handle_t importBuffer(const native_handle_t* raw) {
    if (raw == nullptr) return nullptr;
    const Gralloc& g = gralloc();
    if (!g.ready) return nullptr;
    // A native_handle starts with version == sizeof(native_handle_t). The MIVI core hands the
    // buffers of its internal streams (the ZSL queue of mivivendorstreamconfig) as a pointer to
    // the handle field of their ANativeWindowBuffer, i.e. a buffer_handle_t* (04/12/2026:
    // +0 a heap pointer, +8 the usage 0x20000, then zeros); the framework's buffers come as the
    // handle itself. Both are accepted.
    if (raw->version != static_cast<int>(sizeof(native_handle_t))) {
        const native_handle_t* inner = findHandle(raw);
        if (inner == nullptr) {
            uint64_t words[6] = {};
            safeRead(raw, words, sizeof(words));
            ALOGE("importBuffer: %p is neither a native handle nor a pointer to one "
                  "(%#llx %#llx %#llx %#llx %#llx %#llx)", raw,
                  (unsigned long long)words[0], (unsigned long long)words[1],
                  (unsigned long long)words[2], (unsigned long long)words[3],
                  (unsigned long long)words[4], (unsigned long long)words[5]);
            return nullptr;
        }
        static std::once_flag noted;
        std::call_once(noted, [] { ALOGI("importBuffer: buffer_handle_t* from the MIVI core"); });
        raw = inner;
    }
    {
        // Diagnostics (04/12/2026): the handle layout (which fd holds the image).
        static std::atomic<int> logged{0};
        if (logged++ < 4) {
            char sizes[160] = {};
            int used = 0;
            for (int i = 0; i < raw->numFds && i < 4 && used < 140; ++i) {
                off_t s = lseek(raw->data[i], 0, SEEK_END);
                used += snprintf(sizes + used, sizeof(sizes) - used, " fd%d=%lld", i,
                                 static_cast<long long>(s));
            }
            ALOGI("importBuffer: handle fds %d ints %d:%s", raw->numFds, raw->numInts, sizes);
        }
    }
    if (g.aimapper != nullptr) {
        // The mapper clones the handle itself; its import is freed with freeBuffer.
        buffer_handle_t imported = nullptr;
        const AIMapper_Error err = g.aimapper->v5.importBuffer(raw, &imported);
        if (err != AIMAPPER_ERROR_NONE || imported == nullptr) {
            ALOGE("importBuffer: Stable-C mapper %d (fds %d, ints %d)", static_cast<int>(err), raw->numFds,
                  raw->numInts);
            return nullptr;
        }
        return imported;
    }
    if (g.useLibui) {
        // The mapper clones the handle itself; its import is freed with freeBuffer.
        buffer_handle_t imported = nullptr;
        const int err = g.libui.import(g.libui.self, raw, &imported);
        if (err != 0 || imported == nullptr) {
            ALOGE("importBuffer: mapper %d (fds %d, ints %d)", err, raw->numFds, raw->numInts);
            return nullptr;
        }
        return imported;
    }
    native_handle_t* clone = native_handle_clone(raw);
    if (clone == nullptr) {
        ALOGE("importBuffer: clone failed (fds %d, ints %d, errno %d)", raw->numFds, raw->numInts,
              errno);
        return nullptr;
    }
    int err;
    if (g.device != nullptr) {
        err = g.retain(g.device, clone);
    } else {
        auto* module = reinterpret_cast<const gralloc_module_t*>(g.module);
        err = module->registerBuffer(module, clone);
    }
    if (err != 0) {
        ALOGE("importBuffer: %d (fds %d, ints %d)", err, raw->numFds, raw->numInts);
        dropClone(clone);
        return nullptr;
    }
    return clone;
}

void freeBuffer(buffer_handle_t handle) {
    if (handle == nullptr) return;
    const Gralloc& g = gralloc();
    if (g.aimapper != nullptr) {
        const AIMapper_Error err = g.aimapper->v5.freeBuffer(handle);
        if (err != AIMAPPER_ERROR_NONE) ALOGW("freeBuffer: Stable-C mapper %d", static_cast<int>(err));
        return;
    }
    if (g.useLibui) {
        const int err = g.libui.release(g.libui.self, handle);
        if (err != 0) ALOGW("freeBuffer: mapper %d", err);
        return;
    }
    auto* clone = const_cast<native_handle_t*>(handle);
    if (g.device != nullptr) {
        int err = g.release(g.device, clone);
        if (err != 0) ALOGW("freeBuffer: %d", err);
        if (!g.releaseImpliesDelete) dropClone(clone);
    } else {
        auto* module = reinterpret_cast<const gralloc_module_t*>(g.module);
        module->unregisterBuffer(module, clone);
        dropClone(clone);
    }
}

}  // namespace hyos::micam

namespace hyos::micam {

bool isEmptyBuffer(const native_handle_t* raw) {
    if (raw == nullptr) return true;
    if (isHandle(raw)) return false;
    return findHandle(raw) == nullptr;
}

}  // namespace hyos::micam

namespace hyos::micam {

bool swapChroma(buffer_handle_t handle, uint32_t width, uint32_t height, bool* hardware) {
    if (hardware != nullptr) *hardware = false;
    if (handle == nullptr || handle->numFds < 1 || width == 0 || height == 0) return false;
    const int fd = handle->data[0];
    const off_t size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    const size_t luma = static_cast<size_t>(width) * height;
    const size_t chroma = luma / 2;
    if (size < 0 || static_cast<size_t>(size) < luma + chroma) return false;
    // The MSCL: the same buffer as NV21 in and NV12 out, 1:1 (exact and safe in place, hwscaler.h).
    if (!hyos::mscl::softwareForced()) {
        hyos::mscl::Frame in;
        in.format = hyos::mscl::Format::kNv21;
        in.stride = width;
        in.rows = height;
        in.fd[0] = fd;
        in.rect = {0, 0, width, height};
        hyos::mscl::Frame out = in;
        out.format = hyos::mscl::Format::kNv12;
        if (hyos::mscl::scale(in, out, 500)) {
            if (hardware != nullptr) *hardware = true;
            return true;
        }
    }
    void* map = mmap(nullptr, static_cast<size_t>(size), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) return false;
    dma_buf_sync sync{DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW};
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    auto* words = reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(map) + luma);
    const size_t count = chroma / sizeof(uint64_t);
    for (size_t i = 0; i < count; ++i) {
        const uint64_t x = words[i];
        words[i] = ((x & 0x00ff00ff00ff00ffULL) << 8) | ((x >> 8) & 0x00ff00ff00ff00ffULL);
    }
    auto* tail = reinterpret_cast<uint8_t*>(words + count);
    for (size_t i = 0; i + 1 < chroma % sizeof(uint64_t); i += 2) std::swap(tail[i], tail[i + 1]);
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW;
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    munmap(map, static_cast<size_t>(size));
    return true;
}

bool copyFrame(buffer_handle_t from, buffer_handle_t to, uint32_t width, uint32_t height) {
    if (from == nullptr || to == nullptr || from->numFds < 1 || to->numFds < 1 || width == 0 || height == 0) {
        return false;
    }
    const size_t bytes = static_cast<size_t>(width) * height * 3 / 2;
    const int src = from->data[0], dst = to->data[0];
    const off_t srcSize = lseek(src, 0, SEEK_END), dstSize = lseek(dst, 0, SEEK_END);
    if (srcSize < 0 || dstSize < 0 || static_cast<size_t>(srcSize) < bytes || static_cast<size_t>(dstSize) < bytes) {
        return false;
    }
    void* in = mmap(nullptr, static_cast<size_t>(srcSize), PROT_READ, MAP_SHARED, src, 0);
    if (in == MAP_FAILED) return false;
    void* out = mmap(nullptr, static_cast<size_t>(dstSize), PROT_READ | PROT_WRITE, MAP_SHARED, dst, 0);
    if (out == MAP_FAILED) {
        munmap(in, static_cast<size_t>(srcSize));
        return false;
    }
    dma_buf_sync read{DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ}, write{DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE};
    ioctl(src, DMA_BUF_IOCTL_SYNC, &read);
    ioctl(dst, DMA_BUF_IOCTL_SYNC, &write);
    memcpy(out, in, bytes);
    read.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    write.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE;
    ioctl(src, DMA_BUF_IOCTL_SYNC, &read);
    ioctl(dst, DMA_BUF_IOCTL_SYNC, &write);
    munmap(out, static_cast<size_t>(dstSize));
    munmap(in, static_cast<size_t>(srcSize));
    return true;
}

bool yuvPlanesOf(buffer_handle_t handle, YuvPlanes* out) {
    const Gralloc& g = gralloc();
    if (g.aimapper == nullptr || handle == nullptr || out == nullptr) return false;
    constexpr int64_t kPlaneLayouts = 15;  // StandardMetadataType.PLANE_LAYOUTS
    uint8_t bytes[4096];
    const int32_t size = g.aimapper->v5.getStandardMetadata(handle, kPlaneLayouts, bytes, sizeof(bytes));
    if (size <= 0 || size > static_cast<int32_t>(sizeof(bytes))) return false;
    // The encoding of android.hardware.graphics.common.PlaneLayout[] (gralloc4 encodeMetadata): the
    // MetadataType header (string, int64), the count, then per plane its components (string, type,
    // offsetInBits, sizeInBits) and eight int64 values.
    size_t at = 0;
    auto integer = [&](int64_t* v) {
        if (static_cast<size_t>(size) - at < sizeof(*v)) return false;
        memcpy(v, bytes + at, sizeof(*v));
        at += sizeof(*v);
        return true;
    };
    auto skipString = [&]() {
        int64_t length = 0;
        if (!integer(&length) || length < 0 || static_cast<uint64_t>(length) > static_cast<size_t>(size) - at) return false;
        at += static_cast<size_t>(length);
        return true;
    };
    int64_t type = 0, count = 0;
    if (!skipString() || !integer(&type) || type != kPlaneLayouts || !integer(&count) || count != 2) return false;
    constexpr int64_t kY = 1, kCb = 2, kCr = 4;  // PlaneLayoutComponentType
    int64_t values[2][8] = {};
    int64_t cbBits = -1, crBits = -1;
    bool luma = false;
    for (int p = 0; p < 2; ++p) {
        int64_t components = 0;
        if (!integer(&components) || components < 1 || components > 4) return false;
        for (int64_t c = 0; c < components; ++c) {
            int64_t value = 0, offsetBits = 0, sizeBits = 0;
            if (!skipString() || !integer(&value) || !integer(&offsetBits) || !integer(&sizeBits)) return false;
            if (p == 0 && value == kY) luma = true;
            if (p == 1 && value == kCb) cbBits = offsetBits;
            if (p == 1 && value == kCr) crBits = offsetBits;
        }
        for (int64_t& v : values[p])
            if (!integer(&v)) return false;
    }
    // values: offsetInBytes, sampleIncrementInBits, strideInBytes, widthInSamples, heightInSamples,
    // totalSizeInBytes, horizontalSubsampling, verticalSubsampling.
    if (!luma || cbBits < 0 || crBits < 0 || values[0][1] != 8 || values[1][1] != 16 || values[0][2] <= 0 ||
        values[1][2] <= 0) {
        return false;
    }
    out->lumaOffset = values[0][0];
    out->chromaOffset = values[1][0];
    out->lumaStride = static_cast<uint32_t>(values[0][2]);
    out->chromaStride = static_cast<uint32_t>(values[1][2]);
    out->vuOrder = crBits < cbBits;
    return true;
}

bool scaleRaw16(buffer_handle_t handle, uint32_t width, uint32_t height, int mul, int add, int max) {
    if (handle == nullptr || handle->numFds < 1 || width == 0 || height == 0 || mul < 1) return false;
    const int fd = handle->data[0];
    const off_t size = lseek(fd, 0, SEEK_END);
    const size_t count = static_cast<size_t>(width) * height;
    if (size < 0 || static_cast<size_t>(size) < count * sizeof(uint16_t)) return false;
    void* map = mmap(nullptr, static_cast<size_t>(size), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) return false;
    dma_buf_sync sync{DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW};
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    auto* px = static_cast<uint16_t*>(map);
    const uint32_t m = static_cast<uint32_t>(mul), a = static_cast<uint32_t>(add), top = static_cast<uint32_t>(max);
    for (size_t i = 0; i < count; ++i) {
        const uint32_t v = px[i] * m + a;
        px[i] = static_cast<uint16_t>(v < top ? v : top);
    }
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW;
    ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    munmap(map, static_cast<size_t>(size));
    return true;
}

}  // namespace hyos::micam
