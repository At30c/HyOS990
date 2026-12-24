// HyOS990: the DMA-BUF heap allocations of the MIVI stack on the Exynos 4.19 ION.
//
// rodin's libmialgoengine (MiaBufferManager::allocateIonBuffer -> ionMemAlloc ->
// DmabufHeapAllocSystem), libmicamera_hal_core and libcom.xiaomi.ionutils allocate their
// intermediate buffers through libdmabufheap's C API. The S20+ kernel has no /dev/dma_heap, only the
// legacy ION, and the libdmabufheap of the LineageOS vendor of 19/12/2026 no longer falls back to ION
// (no /dev/ion in it; the vendor of 21/11 still did): every engine buffer failed ("Could not open
// DMA-BUF heap named: system", MFNR GetOutputError, no photo saved on 0.4.1, 23/12/2026).
// This executable, first in the linker's global group, defines both entry points (like the jpeg_*
// ones): the vendor's own function first, and when it fails an ION allocation from the system heap
// (ION_HEAP_TYPE_SYSTEM, found with ION_IOC_HEAP_QUERY; cached when the CPU accesses the buffer, as
// libdmabufheap's legacy ION path did; the callers sync with DMA_BUF_IOCTL_SYNC). The ION uapi is the
// one of modules/exynos990/wfd/MfcEncoder.cpp. By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosDmabufHeap"

#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>

#include <log/log.h>

namespace {

// ION uapi of the Exynos 4.19 kernel (drivers/staging/android/uapi/ion.h).
struct IonAllocationData {
    uint64_t len;
    uint32_t heapIdMask;
    uint32_t flags;
    uint32_t fd;
    uint32_t unused;
};
struct IonHeapData {
    char name[32];
    uint32_t type;
    uint32_t heapId;
    uint32_t size;
    uint32_t heapFlags;
    uint32_t reserved2;
};
struct IonHeapQuery {
    uint32_t cnt;
    uint32_t reserved0;
    uint64_t heaps;
    uint32_t reserved1;
    uint32_t reserved2;
};
constexpr unsigned long kIonAlloc = _IOWR('I', 0, IonAllocationData);
constexpr unsigned long kIonHeapQuery = _IOWR('I', 8, IonHeapQuery);
constexpr uint32_t kIonHeapTypeSystem = 0;
constexpr uint32_t kIonFlagCached = 1;

struct Ion {
    int fd = -1;
    uint32_t systemMask = 0;
};

const Ion& ion() {
    static Ion i;
    static std::once_flag once;
    std::call_once(once, [] {
        i.fd = open("/dev/ion", O_RDONLY | O_CLOEXEC);
        if (i.fd < 0) {
            ALOGE("open /dev/ion: %s", strerror(errno));
            return;
        }
        IonHeapData heaps[32] = {};
        IonHeapQuery q = {};
        q.cnt = 32;
        q.heaps = reinterpret_cast<uintptr_t>(heaps);
        if (ioctl(i.fd, kIonHeapQuery, &q) == 0) {
            for (uint32_t n = 0; n < q.cnt && n < 32; ++n) {
                if (heaps[n].type == kIonHeapTypeSystem) {
                    i.systemMask = 1u << heaps[n].heapId;
                    ALOGI("ION system heap '%.32s' id %u", heaps[n].name, heaps[n].heapId);
                    break;
                }
            }
        } else {
            ALOGW("ION_IOC_HEAP_QUERY: %s", strerror(errno));
        }
        if (i.systemMask == 0) i.systemMask = 1;  // heap 0, the system heap on Exynos
    });
    return i;
}

int ionAlloc(size_t len, bool cached, const char* what) {
    const Ion& i = ion();
    if (i.fd < 0 || len == 0) return -EINVAL;
    IonAllocationData a = {};
    a.len = len;
    a.heapIdMask = i.systemMask;
    a.flags = cached ? kIonFlagCached : 0;
    if (ioctl(i.fd, kIonAlloc, &a) < 0) {
        const int err = errno;
        ALOGE("ION alloc of %zu bytes for %s: %s", len, what, strerror(err));
        return -err;
    }
    static std::atomic<int> count{0};
    const int n = ++count;
    if (n <= 4 || n % 100 == 0)
        ALOGI("%s: %zu bytes from the ION system heap%s (%d so far)", what, len, cached ? ", cached" : "", n);
    return static_cast<int>(a.fd);
}

template <typename Fn>
Fn next(const char* name) {
    return reinterpret_cast<Fn>(dlsym(RTLD_NEXT, name));
}

}  // namespace

struct BufferAllocator;

extern "C" __attribute__((visibility("default"))) int DmabufHeapAllocSystem(BufferAllocator* allocator, bool cpuAccess,
                                                                            size_t len, unsigned int heapFlags,
                                                                            size_t legacyAlign) {
    using Fn = int (*)(BufferAllocator*, bool, size_t, unsigned int, size_t);
    static const Fn real = next<Fn>("DmabufHeapAllocSystem");
    if (real != nullptr && allocator != nullptr) {
        const int fd = real(allocator, cpuAccess, len, heapFlags, legacyAlign);
        if (fd >= 0) return fd;
    }
    return ionAlloc(len, cpuAccess, "system heap");
}

extern "C" __attribute__((visibility("default"))) int DmabufHeapAlloc(BufferAllocator* allocator, const char* heapName,
                                                                      size_t len, unsigned int heapFlags,
                                                                      size_t legacyAlign) {
    using Fn = int (*)(BufferAllocator*, const char*, size_t, unsigned int, size_t);
    static const Fn real = next<Fn>("DmabufHeapAlloc");
    if (real != nullptr && allocator != nullptr) {
        const int fd = real(allocator, heapName, len, heapFlags, legacyAlign);
        if (fd >= 0) return fd;
    }
    // Every named heap of the MediaTek stack (system, mtk_mm, ...) becomes the ION system heap;
    // only the "-uncached" variants stay uncached.
    const bool uncached = heapName != nullptr && strstr(heapName, "uncached") != nullptr;
    return ionAlloc(len, !uncached, heapName != nullptr ? heapName : "unnamed heap");
}

// For the hwproc plugin's GDC warp (plugins/hwproc/plugin.cpp, loaded into this process): a DMA-BUF of
// len bytes from the ION system heap, cached for the CPU when `cached` is not 0, or a negative errno.
extern "C" __attribute__((visibility("default"))) int hyos_ion_alloc(size_t len, int cached) {
    return ionAlloc(len, cached != 0, "hwproc warp");
}
