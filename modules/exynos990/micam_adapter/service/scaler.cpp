// HyOS990: the YUV scaler of the Exynos MIVI stack. The engine puts rodin's memcpy node between the
// private preview (4032x3024) and the app preview sink (1440x1080, NV21), and between the nodes of
// the photo graphs it keeps; rodin's plugin only copies buffers of the same size and format
// (PluginUtils::miCopyBuffer). scripts/micam_stack.sh patches that plugin (size and format checks
// out, its miCopyBuffer import renamed) to call this function, exported by hyos_micam_service,
// with the same arguments: (output, input) as mialgo2::MiImageBuffer (docs/micam-adapter.md).
// Semi-planar YUV 4:2:0 on both sides, chroma order kept (the Samsung HAL fills the preview as
// NV21 and the app sink is NV21; the photo frames are NV12 on both sides of the photo graphs),
// except into the recording buffers (Exynos NV12M, layoutOf), whose chroma is swapped to U-V.
// Scaling: libyuv ScalePlane + UVScale, bilinear, in parallel horizontal bands (scaleBands), from
// the vendor's libyuv.so, loaded on first use; NV12Scale without those, nearest neighbour without
// libyuv. The box filter read every source line and took 20-50 ms per 4032x3024 frame, enough for
// the Xiaomi FPSChecker to flag frame drops (06/12/2026). Same size: plane copies. By At30c, GPL-3.0-or-later.
#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <log/log.h>

namespace {

struct ImageBuffer {  // mialgo2::MiImageBuffer, the fields used here
    uint32_t format, width, height, stride, scanline, planes;
    uint8_t* plane[3];
};

constexpr char kTag[] = "HyosMicamScaler";

// libyuv: NV12Scale and UVScale work on any interleaved chroma (they scale UV pairs). ScalePlane
// and UVScale return int in current libyuv; the return values are not used.
using Nv12ScaleFn = int (*)(const uint8_t*, int, const uint8_t*, int, int, int, uint8_t*, int,
                            uint8_t*, int, int, int, int);
using PlaneScaleFn = void (*)(const uint8_t*, int, int, int, uint8_t*, int, int, int, int);
constexpr int kFilterBilinear = 2;

struct Yuv {
    Nv12ScaleFn nv12 = nullptr;
    PlaneScaleFn plane = nullptr, uv = nullptr;  // ScalePlane, UVScale
};

const Yuv& yuv() {
    static const Yuv fns = [] {
        Yuv y;
        if (void* lib = dlopen("libyuv.so", RTLD_NOW | RTLD_LOCAL)) {
            y.nv12 = reinterpret_cast<Nv12ScaleFn>(dlsym(lib, "NV12Scale"));
            y.plane = reinterpret_cast<PlaneScaleFn>(dlsym(lib, "ScalePlane"));
            y.uv = reinterpret_cast<PlaneScaleFn>(dlsym(lib, "UVScale"));
        }
        __android_log_print(y.nv12 ? ANDROID_LOG_INFO : ANDROID_LOG_WARN, kTag, "libyuv: %s",
                            y.plane && y.uv ? "ScalePlane + UVScale in bands (bilinear)"
                            : y.nv12        ? "NV12Scale (bilinear)"
                                            : "missing, nearest neighbour");
        return y;
    }();
    return fns;
}

// The /proc/self/maps region holding `address`: bytes from `address` to its end (0 if none), and
// its path, which names a DMA-BUF (for example "anon_inode:dmabuf_ion-1966").
struct Region {
    size_t bytes = 0;
    char name[128] = "";
};

Region regionOf(const void* address) {
    Region region;
    FILE* maps = fopen("/proc/self/maps", "re");
    if (maps == nullptr) return region;
    const uintptr_t a = reinterpret_cast<uintptr_t>(address);
    char line[512];
    while (fgets(line, sizeof(line), maps) != nullptr) {
        uintptr_t start = 0, end = 0;
        if (sscanf(line, "%" SCNxPTR "-%" SCNxPTR, &start, &end) == 2 && a >= start && a < end) {
            region.bytes = end - a;
            sscanf(line, "%*s %*s %*s %*s %*s %127s", region.name);
            break;
        }
    }
    fclose(maps);
    return region;
}

// The chroma plane of an Exynos NV12M recording buffer (0x105) whose luma DMA-BUF is `name`,
// mapped here once per buffer: the engine maps the luma only. The chroma DMA-BUF comes from
// hyos_mapper_nv12m_chroma of the Stable-C mapper loaded in this process (graphics_aidl
// mapper.cpp), looked up until the mapper is loaded. nullptr for any other buffer.
uint8_t* nv12mChroma(const char* name, uint64_t needed) {
    using Fn = int (*)(const char*, int*, uint64_t*, uint32_t*);
    static std::atomic<Fn> query{nullptr};
    struct Mapping {
        std::string name;
        uint8_t* address;
        size_t bytes;
    };
    static std::mutex lock;
    static std::vector<Mapping> mapped;  // most recent last, at most kMappings
    constexpr size_t kMappings = 16;
    if (name[0] == '\0') return nullptr;
    Fn fn = query.load();
    if (fn == nullptr) {
        void* lib = dlopen("/vendor/lib64/hw/mapper.exynos990_compat.so", RTLD_NOW | RTLD_NOLOAD);
        if (lib == nullptr) lib = dlopen("mapper.exynos990_compat.so", RTLD_NOW | RTLD_NOLOAD);
        if (lib != nullptr) fn = reinterpret_cast<Fn>(dlsym(lib, "hyos_mapper_nv12m_chroma"));
        if (fn == nullptr) return nullptr;
        query.store(fn);
    }
    std::lock_guard guard(lock);
    for (const Mapping& m : mapped) {
        if (m.name == name) return m.address;
    }
    int fd = -1;
    uint64_t bytes = 0;
    uint32_t stride = 0;
    if (fn(name, &fd, &bytes, &stride) == 0) return nullptr;
    void* address = bytes >= needed ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
    close(fd);
    if (address == MAP_FAILED) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s: chroma of %" PRIu64 " bytes (%" PRIu64 " needed) not mapped",
                            name, bytes, needed);
        return nullptr;
    }
    if (mapped.size() >= kMappings) {
        munmap(mapped.front().address, mapped.front().bytes);
        mapped.erase(mapped.begin());
    }
    mapped.push_back({name, static_cast<uint8_t*>(address), static_cast<size_t>(bytes)});
    return static_cast<uint8_t*>(address);
}

struct Planes {
    uint8_t* y;
    uint8_t* uv;
    int stride;
    bool uFirst = false;  // chroma in U-V order (NV12): written swapped from the NV21 sources
};

// The layout the engine announces does not always fit the buffer, which is checked against the
// size of its mapping, once per DMA-BUF (the engine reuses a small pool, but maps it again at other addresses):
// - the app's preview buffers are announced with stride 1472 but the dma-buf holds 1440 x 1080 x
//   1.5 (05/12/2026; the LineageOS allocator rounds the stride the mapper does not report): the
//   stride is then the width, and the chroma follows the luma (the engine's plane[1] follows the
//   announced stride: 06/12/2026, write past the end of the app's buffer);
// - the video mode's 1920x1080 preview buffer has stride 1920 but the engine's plane[1] lies past
//   1920 x 1080 (an aligned scanline) and the chroma ran over the end of the 1920 x 1080 x 1.5
//   mapping (06/12/2026, SIGSEGV in UVScale): the chroma then follows the luma.
// - the recording buffers are Exynos NV12M (0x105, record_format.cpp in the adapter), whose chroma
//   is a second DMA-BUF in U-V order (06/12/2026); the engine maps the luma only and announces
//   them as NV21. They are known by their luma DMA-BUF, which the mapper remembers when the engine
//   asks for its size, with the chroma (nv12mChroma).
enum class Layout { kAnnounced, kWidthStride, kChromaAfterLuma, kNv12M };

struct Known {
    Layout layout;
    uint8_t* chroma;  // kNv12M
};

Known layoutOf(const ImageBuffer* b, int stride, const uint8_t* uv) {
    static std::mutex lock;
    static std::unordered_map<std::string, Known> known;
    const Region region = regionOf(b->plane[0]);
    // Keyed by mapping: the region name (the DMA-BUF) and the address, which the engine reuses for
    // other buffers when it maps them again.
    const std::string key =
            std::string(region.name) + "@" + std::to_string(reinterpret_cast<uintptr_t>(b->plane[0]));
    std::lock_guard guard(lock);
    auto it = known.find(key);
    if (it != known.end()) {
        if (it->second.layout != Layout::kNv12M) return it->second;
        // The chroma mapping may have been dropped since (nv12mChroma keeps a few).
        it->second.chroma = nv12mChroma(region.name, 0);
        if (it->second.chroma != nullptr) return it->second;
        known.erase(it);
    }
    const uint64_t bytes = region.bytes;
    const uint64_t luma = static_cast<uint64_t>(stride) * b->height, chroma = luma / 2;
    Layout layout = Layout::kAnnounced;
    uint8_t* const chroma12 =
            bytes != 0 ? nv12mChroma(region.name, static_cast<uint64_t>(stride) * ((b->height + 1) / 2)) : nullptr;
    if (chroma12 != nullptr) {
        layout = Layout::kNv12M;
    } else if (bytes != 0 && static_cast<uint32_t>(stride) != b->width && luma + chroma > bytes) {
        layout = Layout::kWidthStride;
    } else if (bytes != 0 && uv >= b->plane[0] && uv < b->plane[0] + bytes &&
               static_cast<uint64_t>(uv - b->plane[0]) + chroma > bytes && luma + chroma <= bytes) {
        layout = Layout::kChromaAfterLuma;
    }
    if (known.size() > 64) known.clear();
    known.emplace(key, Known{layout, chroma12});
    __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u stride %d, chroma at +%td, in %" PRIu64 " mapped bytes: %s",
                        b->width, b->height, stride, uv - b->plane[0], bytes,
                        layout == Layout::kNv12M             ? "Exynos NV12M, chroma written as U-V in its own buffer"
                        : layout == Layout::kWidthStride     ? "stride taken as the width, chroma after the luma"
                        : layout == Layout::kChromaAfterLuma ? "chroma moved right after the luma"
                                                             : "as announced");
    return Known{layout, chroma12};
}

Planes planesOf(const ImageBuffer* b) {
    int stride = static_cast<int>(b->stride ? b->stride : b->width);
    uint8_t* uv = b->plane[1];
    if (uv == nullptr) {
        const uint32_t lines = b->scanline && stride == static_cast<int>(b->stride) ? b->scanline : b->height;
        uv = b->plane[0] + static_cast<uint64_t>(stride) * lines;
    }
    const Known layout = layoutOf(b, stride, uv);
    switch (layout.layout) {
        case Layout::kNv12M:
            return {b->plane[0], layout.chroma, stride, true};
        case Layout::kWidthStride:
            stride = static_cast<int>(b->width);
            [[fallthrough]];
        case Layout::kChromaAfterLuma:
            uv = b->plane[0] + static_cast<uint64_t>(stride) * b->height;
            break;
        case Layout::kAnnounced:
            break;
    }
    return {b->plane[0], uv, stride};
}

void nearest(const Planes& s, uint32_t sw, uint32_t sh, const Planes& d, uint32_t dw, uint32_t dh) {
    for (uint32_t y = 0; y < dh; ++y) {
        const uint8_t* srow = s.y + static_cast<uint64_t>(y * sh / dh) * s.stride;
        uint8_t* drow = d.y + static_cast<uint64_t>(y) * d.stride;
        for (uint32_t x = 0; x < dw; ++x) drow[x] = srow[x * sw / dw];
    }
    for (uint32_t y = 0; y < dh / 2; ++y) {
        const uint8_t* srow = s.uv + static_cast<uint64_t>(y * sh / dh) * s.stride;
        uint8_t* drow = d.uv + static_cast<uint64_t>(y) * d.stride;
        for (uint32_t x = 0; x < dw / 2; ++x) {
            const uint32_t sx = (x * sw / dw) * 2;
            drow[2 * x] = srow[sx];
            drow[2 * x + 1] = srow[sx + 1];
        }
    }
}

void copyPlane(const uint8_t* src, int sstride, uint8_t* dst, int dstride, uint32_t width, uint32_t rows) {
    if (sstride == dstride && static_cast<uint32_t>(sstride) == width) {
        memcpy(dst, src, static_cast<size_t>(width) * rows);
        return;
    }
    for (uint32_t r = 0; r < rows; ++r) {
        memcpy(dst + static_cast<uint64_t>(r) * dstride, src + static_cast<uint64_t>(r) * sstride, width);
    }
}

std::atomic<int> gCalls{0};
// One bilinear scale from the 4032x3024 private preview took 16-19 ms (06/12/2026; the
// preview graph scales it twice per frame, for the app preview and the app's YUV stream, and
// the realtime post-processor dropped frames). The output is cut into kBands horizontal bands
// scaled in parallel, each from its own source rows (even rows, so the chroma rows match);
// the bilinear phase restarts at each band edge, which is not visible at preview size.
constexpr uint32_t kBands = 4;

int scaleBands(const Yuv& y, const Planes& s, uint32_t sw, uint32_t sh, const Planes& d,
               uint32_t dw, uint32_t dh) {
    if (y.plane == nullptr || y.uv == nullptr || dh < 2 * kBands * 2) {
        return y.nv12(s.y, s.stride, s.uv, s.stride, static_cast<int>(sw), static_cast<int>(sh),
                      d.y, d.stride, d.uv, d.stride, static_cast<int>(dw), static_cast<int>(dh),
                      kFilterBilinear);
    }
    auto band = [&](uint32_t b) {
        const uint32_t d0 = (dh * b / kBands) & ~1u, d1 = b + 1 == kBands ? dh : (dh * (b + 1) / kBands) & ~1u;
        const uint32_t s0 = static_cast<uint32_t>(static_cast<uint64_t>(d0) * sh / dh) & ~1u;
        const uint32_t s1 = b + 1 == kBands ? sh : static_cast<uint32_t>(static_cast<uint64_t>(d1) * sh / dh) & ~1u;
        y.plane(s.y + static_cast<uint64_t>(s0) * s.stride, s.stride, static_cast<int>(sw), static_cast<int>(s1 - s0),
                d.y + static_cast<uint64_t>(d0) * d.stride, d.stride, static_cast<int>(dw), static_cast<int>(d1 - d0),
                kFilterBilinear);
        y.uv(s.uv + static_cast<uint64_t>(s0 / 2) * s.stride, s.stride, static_cast<int>(sw / 2),
             static_cast<int>((s1 - s0) / 2), d.uv + static_cast<uint64_t>(d0 / 2) * d.stride, d.stride,
             static_cast<int>(dw / 2), static_cast<int>((d1 - d0) / 2), kFilterBilinear);
    };
    std::thread workers[kBands - 1];
    for (uint32_t b = 1; b < kBands; ++b) workers[b - 1] = std::thread(band, b);
    band(0);
    for (auto& w : workers) w.join();
    return 0;
}

// Swaps the two chroma bytes of every pair of `d` (NV21 <-> NV12), in place.
void swapChroma(const Planes& d, uint32_t width, uint32_t height) {
    for (uint32_t r = 0; r < (height + 1) / 2; ++r) {
        uint8_t* row = d.uv + static_cast<uint64_t>(r) * d.stride;
        for (uint32_t x = 0; x + 1 < width; x += 2) {
            const uint8_t first = row[x];
            row[x] = row[x + 1];
            row[x + 1] = first;
        }
    }
}

std::atomic<int64_t> gScaleUs{0};
constexpr int kTimingEvery = 120;  // scaled calls between two timing lines
std::atomic<int> gScaled{0};

}  // namespace

extern "C" __attribute__((visibility("default"))) int hyos_micam_resize(ImageBuffer* dst,
                                                                        ImageBuffer* src) {
    if (dst == nullptr || src == nullptr || dst->plane[0] == nullptr || src->plane[0] == nullptr ||
        dst->width < 2 || dst->height < 2 || src->width < 2 || src->height < 2) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "bad buffers");
        return -1;
    }
    const Planes s = planesOf(src), d = planesOf(dst);
    const uint32_t sw = src->width, sh = src->height, dw = dst->width, dh = dst->height;
    const int call = gCalls++;
    if (call < 2) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u (fmt %#x, stride %d) -> %ux%u (fmt %#x, stride %d)",
                            sw, sh, src->format, s.stride, dw, dh, dst->format, d.stride);
    }
    if (sw == dw && sh == dh) {
        copyPlane(s.y, s.stride, d.y, d.stride, dw, dh);
        copyPlane(s.uv, s.stride, d.uv, d.stride, dw, dh / 2);
        if (s.uFirst != d.uFirst) swapChroma(d, dw, dh);
        return 0;
    }
    const Yuv& y = yuv();
    if (y.nv12 != nullptr || (y.plane != nullptr && y.uv != nullptr)) {
        const auto start = std::chrono::steady_clock::now();
        const int r = scaleBands(y, s, sw, sh, d, dw, dh);
        const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(
                               std::chrono::steady_clock::now() - start).count();
        const int64_t total = gScaleUs += us;
        if (++gScaled % kTimingEvery == 0) {
            gScaleUs -= total;
            __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u -> %ux%u: %" PRId64 " us per call (last %d)",
                                sw, sh, dw, dh, total / kTimingEvery, kTimingEvery);
        }
        if (r == 0) {
            if (s.uFirst != d.uFirst) swapChroma(d, dw, dh);
            return 0;
        }
        __android_log_print(ANDROID_LOG_WARN, kTag, "libyuv scale %d: nearest neighbour", r);
    }
    nearest(s, sw, sh, d, dw, dh);
    if (s.uFirst != d.uFirst) swapChroma(d, dw, dh);
    return 0;
}
