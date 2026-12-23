// HyOS990: the YUV scaler of the Exynos MIVI stack. The engine puts rodin's memcpy node between the
// private preview (4032x3024) and the app preview sink (1440x1080, NV21), and between the nodes of
// the photo graphs it keeps; rodin's plugin only copies buffers of the same size and format
// (PluginUtils::miCopyBuffer). scripts/micam_stack.sh patches that plugin (size and format checks
// out, its miCopyBuffer import renamed) to call this function, exported by hyos_micam_service,
// with the same arguments: (output, input) as mialgo2::MiImageBuffer (docs/micam-adapter.md).
// Semi-planar YUV 4:2:0 on both sides, chroma order kept (the Samsung HAL fills the preview as
// NV21 and the app sink is NV21; the photo frames are NV12 on both sides of the photo graphs),
// except into the recording buffers (Exynos NV12M, layoutOf), whose chroma is swapped to U-V.
// Scaling and copies run on the Exynos MSCL hardware scaler through our own V4L2 client
// (src/hwscaler.h) when both buffers are DMA-BUFs it can describe (08/12/2026); otherwise on the CPU:
// libyuv ScalePlane + UVScale, bilinear, in parallel horizontal bands (scaleBands), from
// the vendor's libyuv.so, loaded on first use; NV12Scale without those, nearest neighbour without
// libyuv. The box filter read every source line and took 20-50 ms per 4032x3024 frame, enough for
// the Xiaomi FPSChecker to flag frame drops (06/12/2026). Same size: plane copies.
// The MSCL takes the DMA-BUF of each buffer: the buffer's own fd[0] when it names the mapping at
// plane[0], else a descriptor found by that mapping's name (src/dmabuf_find.h; 22/12/2026, for
// rodin's swflip, which hands no fds). mirrorImage (scaler.h) is the front camera mirror of the
// photo on the MSCL, called by service/swflip_compat.cpp. By At30c, GPL-3.0-or-later.
#include "scaler.h"

#include <dlfcn.h>
#include <sys/mman.h>
#include <unistd.h>

#include <cinttypes>
#include <cstdint>
#include <cstdio>
#include <cstring>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include <log/log.h>

#include "../src/dmabuf_find.h"
#include "../src/hwscaler.h"

// service/mapper_compat.cpp
extern "C" int hyos_mapper_nv12m_chroma(const char* name, int* fd, uint64_t* bytes, uint32_t* stride);

using hyos::micam::ImageBuffer;

namespace {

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

// The chroma plane of an Exynos NV12M recording buffer (0x105) whose luma DMA-BUF is `name`,
// mapped here once per buffer: the engine maps the luma only. The chroma DMA-BUF comes from
// hyos_mapper_nv12m_chroma of this executable (service/mapper_compat.cpp, which sees the buffer
// when the engine asks for its size; until 19/12/2026 the compat Stable-C mapper of the vendor
// kept it). nullptr for any other buffer.
using ChromaQuery = int (*)(const char*, int*, uint64_t*, uint32_t*);

ChromaQuery chromaQuery() { return hyos_mapper_nv12m_chroma; }

// A new fd of the chroma DMA-BUF of the NV12M buffer whose luma DMA-BUF is `name` (the caller
// closes it), or -1.
int nv12mChromaFd(const char* name) {
    const ChromaQuery fn = chromaQuery();
    int fd = -1;
    uint64_t bytes = 0;
    uint32_t stride = 0;
    if (fn == nullptr || name[0] == '\0' || fn(name, &fd, &bytes, &stride) == 0) return -1;
    return fd;
}

uint8_t* nv12mChroma(const char* name, uint64_t needed) {
    using Fn = ChromaQuery;
    struct Mapping {
        std::string name;
        uint8_t* address;
        size_t bytes;
    };
    static std::mutex lock;
    static std::vector<Mapping> mapped;  // most recent last, at most kMappings
    constexpr size_t kMappings = 16;
    if (name[0] == '\0') return nullptr;
    const Fn fn = chromaQuery();
    if (fn == nullptr) return nullptr;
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
    // For the hardware scaler (scaleHardware): the name of the mapping at plane[0], which finds its
    // DMA-BUF (and the NV12M chroma DMA-BUF), and its bytes from plane[0] to its end, which equal
    // the DMA-BUF's size when plane[0] is at its start and the whole buffer is mapped.
    uint64_t mapped = 0;
    std::string region;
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
    uint64_t mapped;  // bytes from plane[0] to the end of its mapping (0: not found in the maps)
    std::string region;
};

// Bytes of a DMA-BUF (its file size), 0 if not one.
uint64_t dmabufSize(int fd) {
    if (fd < 0) return 0;
    const off_t size = lseek(fd, 0, SEEK_END);
    lseek(fd, 0, SEEK_SET);
    return size > 0 ? static_cast<uint64_t>(size) : 0;
}

Known layoutOf(const ImageBuffer* b, int stride, const uint8_t* uv) {
    static std::mutex lock;
    static std::unordered_map<std::string, Known> known;
    // /proc/self/maps is not read atomically: while other threads map and unmap buffers a region can
    // be skipped. The announced layout then wrote past the end of the app's 1440x1080 buffer
    // (stride 1472, SIGSEGV in UVScale, 12/12/2026), so regionOf reads it again, and failing that
    // the DMA-BUF's own size is taken (plane[0] is at its start for these buffers) and nothing is kept.
    const hyos::dmabuf::Region region = hyos::dmabuf::regionOf(b->plane[0]);
    const bool mapped = region.found();
    const uint64_t mappedBytes = mapped ? region.end - reinterpret_cast<uintptr_t>(b->plane[0]) : 0;
    // Keyed by mapping: the region name (the DMA-BUF) and the address, which the engine reuses for
    // other buffers when it maps them again.
    const std::string key = region.name + "@" + std::to_string(reinterpret_cast<uintptr_t>(b->plane[0]));
    std::lock_guard guard(lock);
    auto it = mapped ? known.find(key) : known.end();
    if (it != known.end()) {
        if (it->second.layout != Layout::kNv12M) return it->second;
        // The chroma mapping may have been dropped since (nv12mChroma keeps a few).
        it->second.chroma = nv12mChroma(region.name.c_str(), 0);
        if (it->second.chroma != nullptr) return it->second;
        known.erase(it);
    }
    const uint64_t fdBytes = dmabufSize(b->fd[0]);
    const uint64_t bytes = mapped ? mappedBytes : fdBytes;
    const uint64_t luma = static_cast<uint64_t>(stride) * b->height, chroma = luma / 2;
    Layout layout = Layout::kAnnounced;
    uint8_t* const chroma12 =
            bytes != 0 ? nv12mChroma(region.name.c_str(), static_cast<uint64_t>(stride) * ((b->height + 1) / 2)) : nullptr;
    if (chroma12 != nullptr) {
        layout = Layout::kNv12M;
    } else if (bytes != 0 && static_cast<uint32_t>(stride) != b->width && luma + chroma > bytes) {
        layout = Layout::kWidthStride;
    } else if (bytes != 0 && uv >= b->plane[0] && uv < b->plane[0] + bytes &&
               static_cast<uint64_t>(uv - b->plane[0]) + chroma > bytes && luma + chroma <= bytes) {
        layout = Layout::kChromaAfterLuma;
    }
    if (mapped) {
        if (known.size() > 64) known.clear();
        known.emplace(key, Known{layout, chroma12, mappedBytes, region.name});
    }
    __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u stride %d, chroma at +%td, in %" PRIu64 " %s bytes: %s; fd %d %d %d (%" PRIu64 " bytes), %s",
                        b->width, b->height, stride, uv - b->plane[0], bytes, mapped ? "mapped" : "DMA-BUF (not in maps)",
                        layout == Layout::kNv12M             ? "Exynos NV12M, chroma written as U-V in its own buffer"
                        : layout == Layout::kWidthStride     ? "stride taken as the width, chroma after the luma"
                        : layout == Layout::kChromaAfterLuma ? "chroma moved right after the luma"
                                                             : "as announced",
                        b->fd[0], b->fd[1], b->fd[2], fdBytes, mapped ? region.name.c_str() : "no mapping name");
    return Known{layout, chroma12, mappedBytes, region.name};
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
            return {b->plane[0], layout.chroma, stride, true, layout.mapped, layout.region};
        case Layout::kWidthStride:
            stride = static_cast<int>(b->width);
            [[fallthrough]];
        case Layout::kChromaAfterLuma:
            uv = b->plane[0] + static_cast<uint64_t>(stride) * b->height;
            break;
        case Layout::kAnnounced:
            break;
    }
    return {b->plane[0], uv, stride, false, layout.mapped, layout.region};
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

// The DMA-BUF mapped at plane[0], from its start: the buffer's own fd[0] when it is that file (same
// name), else a descriptor found by the mapping's name when that name is the buffer's alone (the
// Exynos ION names; rodin's swflip leaves fd[] at 0; the new descriptor goes to *owned, which the
// caller closes). -1 when there is none, or when plane[0] is not at the start of the whole DMA-BUF.
int lumaFd(const ImageBuffer* b, const Planes& p, int* owned) {
    if (p.mapped == 0 || !hyos::dmabuf::isDmabufName(p.region)) return -1;
    int fd = b->fd[0] >= 0 && hyos::dmabuf::fdName(b->fd[0]) == p.region ? b->fd[0] : -1;
    if (fd < 0 && hyos::dmabuf::isUniqueName(p.region)) fd = *owned = hyos::dmabuf::dupNamed(p.region);
    if (fd < 0 || dmabufSize(fd) != p.mapped) return -1;
    return fd;
}

// The MSCL description of a buffer (hwscaler.h): its luma DMA-BUF from offset 0 (lumaFd; a found
// descriptor in *owned), the luma rows the chroma follows (single-buffer layouts) or the NV12M
// chroma DMA-BUF (a new fd in *chromaFd). The caller closes *owned and *chromaFd. False when the
// buffer does not fit the hardware.
bool hardwareFrame(const ImageBuffer* b, const Planes& p, hyos::mscl::Frame& f, int* owned, int* chromaFd) {
    if (p.stride <= 0) return false;
    const int fd = lumaFd(b, p, owned);
    if (fd < 0) return false;
    f.stride = static_cast<uint32_t>(p.stride);
    f.fd[0] = fd;
    f.rect = {0, 0, b->width, b->height};
    if (p.uFirst) {
        *chromaFd = nv12mChromaFd(p.region.c_str());
        if (*chromaFd < 0) return false;
        f.format = hyos::mscl::Format::kNv12M;
        f.rows = b->height;
        f.fd[1] = *chromaFd;
        return true;
    }
    const uint64_t offset = static_cast<uint64_t>(p.uv - p.y);
    if (p.uv < p.y || offset % f.stride != 0) return false;
    f.format = hyos::mscl::Format::kNv21;  // the chroma order is kept, whatever it is
    f.rows = static_cast<uint32_t>(offset / f.stride);
    return f.rows >= b->height;
}

constexpr int kTimingEvery = 120;  // scaled calls between two timing lines
std::atomic<int> gHardware{0}, gHardwareFailed{0};
std::atomic<int64_t> gHardwareUs{0};

// The zoom the seamless zoom camera's request left past the HAL crop for the buffer `fd`
// (hyos_micam_fusion_crop of libmicamera_adapter.so, in this process), 1 when there is none.
float fusionCrop(int fd) {
    using CropFn = float (*)(int);
    static const CropFn fn = [] {
        void* sym = dlsym(RTLD_DEFAULT, "hyos_micam_fusion_crop");
        if (sym == nullptr) {
            if (void* lib = dlopen("libmicamera_adapter.so", RTLD_NOW | RTLD_NOLOAD)) sym = dlsym(lib, "hyos_micam_fusion_crop");
        }
        __android_log_print(ANDROID_LOG_INFO, kTag, "fusion crop %s", sym != nullptr ? "found" : "not found");
        return reinterpret_cast<CropFn>(sym);
    }();
    return fn != nullptr && fd >= 0 ? fn(fd) : 1.0f;
}

// The preview the ISP already wrote for the frame of the source buffer `fd`, copied into `dst`
// (hyos_micam_anchor_copy of libmicamera_adapter.so: the anchor stream of that request, 23/12/2026).
// False when there is none of the destination's size: the source is scaled as before.
bool anchorCopy(int fd, ImageBuffer* dst, const Planes& d) {
    using CopyFn = int (*)(int, uint32_t, uint32_t, uint8_t*, uint8_t*, int, int, const void*);
    static const CopyFn fn = [] {
        void* sym = dlsym(RTLD_DEFAULT, "hyos_micam_anchor_copy");
        if (sym == nullptr) {
            if (void* lib = dlopen("libmicamera_adapter.so", RTLD_NOW | RTLD_NOLOAD)) sym = dlsym(lib, "hyos_micam_anchor_copy");
        }
        __android_log_print(ANDROID_LOG_INFO, kTag, "preview anchor copy %s", sym != nullptr ? "found" : "not found");
        return reinterpret_cast<CopyFn>(sym);
    }();
    if (fn == nullptr || fd < 0) return false;
    // The destination as the MSCL takes it (the adapter copies the anchor on the MSCL with it).
    hyos::mscl::Frame hw;
    int fds[2] = {-1, -1};  // found luma and chroma descriptors, closed below
    const bool described = !hyos::mscl::softwareForced() && hardwareFrame(dst, d, hw, &fds[0], &fds[1]);
    const bool ok = fn(fd, dst->width, dst->height, d.y, d.uv, d.stride, d.uFirst ? 1 : 0, described ? &hw : nullptr) == 0;
    for (int c : fds)
        if (c >= 0) close(c);
    return ok;
}

// The scale (or copy) on the MSCL of the `crop` rect of the source. False: the CPU does it.
bool scaleHardware(ImageBuffer* dst, ImageBuffer* src, const Planes& s, const Planes& d,
                   const hyos::mscl::Rect& crop) {
    hyos::mscl::Frame fs, fd;
    int fds[4] = {-1, -1, -1, -1};  // found luma and chroma descriptors, closed below
    bool ok = hardwareFrame(src, s, fs, &fds[0], &fds[1]) && hardwareFrame(dst, d, fd, &fds[2], &fds[3]);
    fs.rect = crop;
    ok = ok && hyos::mscl::ratioSupported(crop.w, fd.rect.w) && hyos::mscl::ratioSupported(crop.h, fd.rect.h);
    if (ok && s.uFirst) ok = false;  // NV12M sources are not expected (the CPU swaps their chroma)
    const auto start = std::chrono::steady_clock::now();
    ok = ok && hyos::mscl::scale(fs, fd);
    for (int c : fds)
        if (c >= 0) close(c);
    if (!ok) {
        if (gHardwareFailed++ < 4)
            __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u -> %ux%u: CPU (hardware scaler not usable)",
                                src->width, src->height, dst->width, dst->height);
        return false;
    }
    const int64_t total = gHardwareUs += std::chrono::duration_cast<std::chrono::microseconds>(
                                                 std::chrono::steady_clock::now() - start).count();
    const int n = ++gHardware;
    if (n == 1) __android_log_print(ANDROID_LOG_INFO, kTag, "hardware scaler (MSCL) in use");
    if (n % kTimingEvery == 0) {
        gHardwareUs -= total;
        __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u -> %ux%u: %" PRId64 " us per call on the MSCL (last %d)",
                            src->width, src->height, dst->width, dst->height, total / kTimingEvery, kTimingEvery);
    }
    return true;
}

std::atomic<int64_t> gScaleUs{0};
std::atomic<int> gScaled{0};

constexpr uint32_t kYcbcr420 = 0x23;  // HAL_PIXEL_FORMAT_YCbCr_420_888
constexpr uint32_t kNv21 = 0x11;      // HAL_PIXEL_FORMAT_YCrCb_420_SP

// A same-size pass of src into dst on the MSCL, plain or mirrored (mirrorImage, copyImage): both
// semi-planar 4:2:0 (0x23 or 0x11; the chroma order is kept), different DMA-BUFs, not NV12M.
bool sameSizePass(const ImageBuffer* src, ImageBuffer* dst, hyos::mscl::Flip flip) {
    if (src == nullptr || dst == nullptr || src->plane[0] == nullptr || dst->plane[0] == nullptr) return false;
    if (src->width != dst->width || src->height != dst->height || src->width < 16 || src->height < 16) return false;
    for (const uint32_t format : {src->format, dst->format})
        if (format != kYcbcr420 && format != kNv21) return false;
    const Planes s = planesOf(src), d = planesOf(dst);
    if (s.uFirst || d.uFirst || s.region.empty() || s.region == d.region) return false;  // NV12M, or in place
    hyos::mscl::Frame fs, fd;
    int fds[4] = {-1, -1, -1, -1};
    bool ok = hardwareFrame(src, s, fs, &fds[0], &fds[1]) && hardwareFrame(dst, d, fd, &fds[2], &fds[3]);
    // A mirrored picture has to fill the buffer in the mirrored direction: whether the MSCL mirrors
    // inside the rect or across the whole buffer is not known yet (tests/mscl_test.cpp prints it),
    // so no padding column (horizontal) or row (vertical) is allowed.
    if (ok && flip == hyos::mscl::Flip::kHorizontal) ok = fs.stride == src->width && fd.stride == dst->width;
    if (ok && flip == hyos::mscl::Flip::kVertical) ok = fs.rows == src->height && fd.rows == dst->height;
    if (ok) ok = flip == hyos::mscl::Flip::kNone ? hyos::mscl::scale(fs, fd, 500) : hyos::mscl::mirror(fs, fd, flip, 500);
    for (int c : fds)
        if (c >= 0) close(c);
    return ok;
}

}  // namespace

namespace hyos::micam {

bool mirrorImage(const ImageBuffer* src, ImageBuffer* dst, bool horizontal) {
    return sameSizePass(src, dst, horizontal ? hyos::mscl::Flip::kHorizontal : hyos::mscl::Flip::kVertical);
}

bool copyImage(const ImageBuffer* src, ImageBuffer* dst) { return sameSizePass(src, dst, hyos::mscl::Flip::kNone); }

}  // namespace hyos::micam

extern "C" __attribute__((visibility("default"))) int hyos_micam_resize(ImageBuffer* dst,
                                                                        ImageBuffer* src) {
    if (dst == nullptr || src == nullptr || dst->plane[0] == nullptr || src->plane[0] == nullptr ||
        dst->width < 2 || dst->height < 2 || src->width < 2 || src->height < 2) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "bad buffers");
        return -1;
    }
    Planes s = planesOf(src);
    const Planes d = planesOf(dst);
    uint32_t sw = src->width, sh = src->height;
    const uint32_t dw = dst->width, dh = dst->height;
    const int call = gCalls++;
    if (call < 2) {
        __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u (fmt %#x, stride %d) -> %ux%u (fmt %#x, stride %d)",
                            sw, sh, src->format, s.stride, dw, dh, dst->format, d.stride);
    }
    // A frame of the seamless zoom camera past its HAL crop: the centred 1/zoom of it (even).
    hyos::mscl::Rect crop{0, 0, sw, sh};
    const float zoom = s.uFirst ? 1.0f : fusionCrop(src->fd[0]);
    if (zoom > 1.001f) {
        crop.w = std::max<uint32_t>(4, static_cast<uint32_t>(sw / zoom) & ~1u);
        crop.h = std::max<uint32_t>(4, static_cast<uint32_t>(sh / zoom) & ~1u);
        crop.x = ((sw - crop.w) / 2) & ~1u;
        crop.y = ((sh - crop.h) / 2) & ~1u;
        static std::atomic<int> logged{0};
        if (logged++ % 300 == 0)
            __android_log_print(ANDROID_LOG_INFO, kTag, "%ux%u: fusion crop %.2f -> %ux%u at %u,%u", sw, sh, zoom,
                                crop.w, crop.h, crop.x, crop.y);
    }
    // A downscale of a whole frame the ISP already wrote at the destination's size (the adapter's
    // anchor stream): a 1.5 MP copy instead of scaling the 12 MP frame (23/12/2026).
    if (zoom <= 1.001f && !s.uFirst && (sw != dw || sh != dh) && anchorCopy(src->fd[0], dst, d)) return 0;
    if (scaleHardware(dst, src, s, d, crop)) return 0;
    if (zoom > 1.001f) {  // the CPU paths below scale the whole of s: move it to the crop
        s.y += static_cast<uint64_t>(crop.y) * s.stride + crop.x;
        s.uv += static_cast<uint64_t>(crop.y / 2) * s.stride + crop.x;
        sw = crop.w;
        sh = crop.h;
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
