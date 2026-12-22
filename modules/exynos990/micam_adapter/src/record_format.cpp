// HyOS990: video encoder format of the app's recording stream. The MIVI core gives every
// IMPLEMENTATION_DEFINED app stream the override format YCRCB_420_SP (NV21, 0x11), which the
// MediaTek encoder takes; the Exynos MFC encoder (OMX.Exynos.*.Encoder) accepts no single-buffer
// NV21 ("HAL format(0x11) is not supported"), so it never consumed a frame, cameraserver ran out of
// recording buffers and the recorder failed (06/12/2026). The core's choice is in its policy
// library; instead of patching that binary, the configureStreams of the MIVI AIDL session
// (libmicamera_aidl_device.so) is wrapped through its vtables: a stream the HAL returns as NV21
// with the VIDEO_ENCODER usage goes to cameraserver as HAL_PIXEL_FORMAT_EXYNOS_YCbCr_420_SP_M
// (0x105, NV12 with the luma and the chroma in two buffers), the format the Samsung camera records
// in. The encoders' input port is multi-plane: the single-buffer NV12 0x123 was shared with the
// metadata buffer as its chroma and the MFC refused it (VIDIOC_QBUF EFAULT, 06/12/2026). The core
// keeps treating the stream as NV21 and the engine maps the luma buffer only (sized by the
// service, service/mapper_compat.cpp; before 19/12/2026 by the compat mapper, graphics_aidl
// mapper.cpp nv12mLumaBytes); the scaler (service/scaler.cpp) maps the chroma buffer
// itself and writes it in U-V order. By At30c, GPL-3.0-or-later.
#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "log.h"
#include "record_format.h"

namespace hyos::micam {
namespace {

// aidl::android::hardware::camera::device::HalStream (NDK backend).
struct HalStream {
    int32_t id;
    int32_t overrideFormat;
    int64_t producerUsage;
    int64_t consumerUsage;
    int32_t maxBuffers;
    int32_t overrideDataSpace;
    std::string physicalCameraId;
    bool supportOffline;
};
static_assert(sizeof(HalStream) == 64 && offsetof(HalStream, physicalCameraId) == 32);

// ndk::ScopedAStatus: one pointer with a non-trivial destructor, so it is returned through x8 like
// the real one. The wrapper hands the same object back; nothing here owns or frees it.
struct Status {
    void* status;
    ~Status() {}
};

using ConfigureFn = Status (*)(void*, const void*, std::vector<HalStream>*);

constexpr int32_t kYcrcb420Sp = 0x11;
constexpr int64_t kVideoEncoder = 0x10000;

ConfigureFn gOriginal[2];

void overrideRecordFormat(std::vector<HalStream>* streams) {
    if (streams == nullptr) return;
    for (HalStream& stream : *streams) {
        if (stream.overrideFormat != kYcrcb420Sp || !(stream.producerUsage & kVideoEncoder)) continue;
        ALOGI("stream %d: recording format NV21 -> Exynos NV12M (0x%x) for the MFC encoder", stream.id,
              kRecordFormat);
        stream.overrideFormat = kRecordFormat;
    }
}

template <int N>
Status configureStreams(void* self, const void* config, std::vector<HalStream>* streams) {
    Status status = gOriginal[N](self, config, streams);
    overrideRecordFormat(streams);
    return status;
}

// Size of the dynamic symbol `name` in the ELF file `path` (bionic has no dladdr1), 0 if absent.
size_t symbolSize(const char* path, const char* name) {
    const int fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return 0;
    struct stat st;
    void* map = fstat(fd, &st) == 0 ? mmap(nullptr, st.st_size, PROT_READ, MAP_PRIVATE, fd, 0) : MAP_FAILED;
    close(fd);
    if (map == MAP_FAILED) return 0;
    const auto* base = static_cast<const uint8_t*>(map);
    const auto size = static_cast<size_t>(st.st_size);
    const auto* header = reinterpret_cast<const ElfW(Ehdr)*>(base);
    size_t result = 0;
    if (size >= sizeof(*header) && header->e_shoff + header->e_shnum * sizeof(ElfW(Shdr)) <= size) {
        const auto* sections = reinterpret_cast<const ElfW(Shdr)*>(base + header->e_shoff);
        for (int i = 0; i < header->e_shnum && result == 0; ++i) {
            const ElfW(Shdr)& symtab = sections[i];
            if (symtab.sh_type != SHT_DYNSYM || symtab.sh_link >= header->e_shnum) continue;
            const ElfW(Shdr)& strtab = sections[symtab.sh_link];
            if (symtab.sh_offset + symtab.sh_size > size || strtab.sh_offset + strtab.sh_size > size) break;
            const auto* symbols = reinterpret_cast<const ElfW(Sym)*>(base + symtab.sh_offset);
            const auto* names = reinterpret_cast<const char*>(base + strtab.sh_offset);
            for (size_t j = 0; j < symtab.sh_size / sizeof(ElfW(Sym)); ++j) {
                if (symbols[j].st_name < strtab.sh_size &&
                    strncmp(names + symbols[j].st_name, name, strtab.sh_size - symbols[j].st_name) == 0) {
                    result = symbols[j].st_size;
                    break;
                }
            }
        }
    }
    munmap(map, size);
    return result;
}

// Replaces, in the vtable `table` of the library, every slot holding `original` with `wrapper`.
int patchVtable(void* lib, const char* table, void* original, void* wrapper) {
    void* vtable = dlsym(lib, table);
    Dl_info info;
    const size_t bytes = vtable != nullptr && dladdr(vtable, &info) != 0 && info.dli_fname != nullptr
                                 ? symbolSize(info.dli_fname, table)
                                 : 0;
    if (bytes == 0) {
        ALOGW("%s: not found", table);
        return 0;
    }
    auto** slots = static_cast<void**>(vtable);
    const size_t count = bytes / sizeof(void*);
    const uintptr_t page = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
    const uintptr_t begin = reinterpret_cast<uintptr_t>(slots) & ~(page - 1);
    const uintptr_t end = (reinterpret_cast<uintptr_t>(slots + count) + page - 1) & ~(page - 1);
    int patched = 0;
    for (size_t i = 0; i < count; ++i) {
        if (slots[i] != original) continue;
        if (patched == 0 &&
            mprotect(reinterpret_cast<void*>(begin), end - begin, PROT_READ | PROT_WRITE) != 0) {
            ALOGE("%s: mprotect failed", table);
            return 0;
        }
        slots[i] = wrapper;
        ++patched;
    }
    if (patched != 0) mprotect(reinterpret_cast<void*>(begin), end - begin, PROT_READ);
    return patched;
}

}  // namespace

void installRecordFormatOverride() {
    void* lib = dlopen("libmicamera_aidl_device.so", RTLD_NOW | RTLD_NOLOAD);
    if (lib == nullptr) {
        ALOGW("libmicamera_aidl_device.so not loaded: recording keeps the core's format");
        return;
    }
    static constexpr struct {
        const char* function;
        const char* table;
    } kTargets[] = {
        {"_ZN4mivi7service26AidlCameraDeviceSessionExt16configureStreamsERKN4aidl7android8hardware6camera"
         "6device19StreamConfigurationEPNSt3__16vectorINS6_9HalStreamENSA_9allocatorISC_EEEE",
         "_ZTVN4mivi7service26AidlCameraDeviceSessionExtE"},
        {"_ZN4mivi7service23AidlCameraDeviceSession16configureStreamsERKN4aidl7android8hardware6camera"
         "6device19StreamConfigurationEPNSt3__16vectorINS6_9HalStreamENSA_9allocatorISC_EEEE",
         "_ZTVN4mivi7service23AidlCameraDeviceSessionE"},
    };
    void* const wrappers[] = {reinterpret_cast<void*>(&configureStreams<0>),
                              reinterpret_cast<void*>(&configureStreams<1>)};
    for (int i = 0; i < 2; ++i) {
        void* original = dlsym(lib, kTargets[i].function);
        if (original == nullptr) {
            ALOGW("%s: not found", kTargets[i].function);
            continue;
        }
        gOriginal[i] = reinterpret_cast<ConfigureFn>(original);
        const int patched = patchVtable(lib, kTargets[i].table, original, wrappers[i]);
        ALOGI("%s: %d configureStreams slot(s) wrapped", kTargets[i].table, patched);
    }
    dlclose(lib);
}

}  // namespace hyos::micam
