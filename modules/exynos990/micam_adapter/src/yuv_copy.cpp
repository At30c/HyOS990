// HyOS990: same-size copies between two semi-planar YUV 4:2:0 gralloc buffers by their plane
// layouts, for the MIVI core's mihal::StreamBufferWraper::copyFromIdenticalFormat
// (service/streambuffer_compat.cpp).
//
// rodin's copyFromIdenticalFormat (libmicamera_hal_core.so, disassembly of 23/12/2026) maps both
// ImageBuffers with processData (GraphicBufferMapper::getAllocationSize, the size of fd 0 in this
// service, then lock) and copies min(size) bytes with one memcpy, whatever the layouts and the
// chroma orders. The core calls it from copyFromImpl for a copy between equal formats (the preview
// frames into its quickview queue, NV21 0x11 to 0x11, every frame) and for NV21 (0x11) into
// YCbCr_420_888 (0x23): the quick thumbnail of a photo ([EarlyPic], the anchor frame of the
// quickview queue copied into the app's YUV stream). Both are the same packed 1440x1080 buffer
// here, so the bytes landed in place, but in V-U order, and the app reads its YCbCr_420_888
// stream as U-V (the Xiaomi stack's convention for 0x23, which the photo frames already follow,
// src/gralloc.h swapChroma): the thumbnail had red and blue swapped (a dark red scene showed blue,
// 23/12/2026) until the gallery opened the saved photo. Here each plane goes where its buffer's
// layout says (the mapper's PLANE_LAYOUTS, src/gralloc.h, or the packed layout when the mapper has
// none) in the chroma order the caller asks for each side, on the MSCL (a 1:1 pass, exact,
// converting the order when the two differ: src/hwscaler.h) when both layouts fit the driver, on
// the CPU otherwise.
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamYuvCopy"

#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cinttypes>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <set>
#include <string>

#include "gralloc.h"
#include "hwscaler.h"
#include "log.h"

namespace {

using hyos::micam::YuvPlanes;

// One buffer as the copy sees it: the luma and the interleaved chroma, each in a DMA-BUF at an
// offset, rows of `stride` bytes.
struct Side {
    int fd[2] = {-1, -1};  // luma, chroma (the same DMA-BUF for a one-buffer layout)
    uint64_t offset[2] = {0, 0};
    uint32_t stride[2] = {0, 0};
    uint64_t size[2] = {0, 0};
    bool vuOrder = false;
};

uint64_t fdSize(int fd) {
    const off_t size = lseek(fd, 0, SEEK_END);
    return size > 0 ? static_cast<uint64_t>(size) : 0;
}

// The layout of `handle` for a `width` x `height` frame (as in mapAnchor of src/session.cpp: Arm's
// multi-plane layouts keep the chroma in the second DMA-BUF, from its start, with an offset the
// first one cannot hold).
// Without a layout from the mapper (the core's buffers, imported by libui: yuvPlanesOf has none for
// them, 23/12/2026), a DMA-BUF in fd 0 too small for any row pitch past the width (16 bytes more
// would not fit) holds the frame packed: pitch = width, chroma right after the luma. That is the
// 1440x1080 preview and YUV buffers of the MIVI streams (2334720 bytes, a 12288-byte metadata fd
// next), as service/scaler.cpp found for the engine's (kWidthStride).
bool packedLayout(buffer_handle_t handle, uint32_t width, uint32_t height, YuvPlanes* p) {
    const uint64_t size = fdSize(handle->data[0]);
    const uint64_t frame = static_cast<uint64_t>(width) * height * 3 / 2;
    const uint64_t wider = static_cast<uint64_t>(width + 16) * height * 3 / 2;
    if (size < frame || size >= wider) return false;
    p->lumaOffset = 0;
    p->lumaStride = p->chromaStride = width;
    p->chromaOffset = static_cast<int64_t>(width) * height;
    p->vuOrder = true;  // what gralloc gives 0x11 and 0x23 here; the caller usually says
    return true;
}

bool describe(buffer_handle_t handle, uint32_t width, uint32_t height, Side* s) {
    YuvPlanes p;
    if (handle == nullptr || handle->numFds < 1) return false;
    if (!hyos::micam::yuvPlanesOf(handle, &p) && !packedLayout(handle, width, height, &p)) return false;
    if (p.lumaStride < width || p.chromaStride < width || p.lumaOffset < 0) return false;
    s->fd[0] = handle->data[0];
    s->size[0] = fdSize(s->fd[0]);
    s->offset[0] = static_cast<uint64_t>(p.lumaOffset);
    s->stride[0] = p.lumaStride;
    s->stride[1] = p.chromaStride;
    s->vuOrder = p.vuOrder;
    const uint64_t lumaBytes = static_cast<uint64_t>(p.lumaStride) * (height - 1) + width;
    const uint64_t chromaBytes = static_cast<uint64_t>(p.chromaStride) * (height / 2 - 1) + width;
    if (s->size[0] == 0 || s->offset[0] + lumaBytes > s->size[0]) return false;
    if (p.chromaOffset >= 0 && static_cast<uint64_t>(p.chromaOffset) + chromaBytes <= s->size[0]) {
        s->fd[1] = s->fd[0];
        s->size[1] = s->size[0];
        s->offset[1] = static_cast<uint64_t>(p.chromaOffset);
        return true;
    }
    if (handle->numFds < 2) return false;
    s->fd[1] = handle->data[1];
    s->size[1] = fdSize(s->fd[1]);
    s->offset[1] = 0;
    return s->size[1] != 0 && chromaBytes <= s->size[1];
}

std::string text(const Side& s) {
    char line[200];
    if (s.fd[1] == s.fd[0]) {
        snprintf(line, sizeof(line), "one DMA-BUF of %" PRIu64 ": luma +%" PRIu64 " pitch %u, chroma +%" PRIu64 " pitch %u, %s",
                 s.size[0], s.offset[0], s.stride[0], s.offset[1], s.stride[1], s.vuOrder ? "V-U" : "U-V");
    } else {
        snprintf(line, sizeof(line), "luma in %" PRIu64 " (+%" PRIu64 ", pitch %u), chroma in its own %" PRIu64 " (pitch %u), %s",
                 s.size[0], s.offset[0], s.stride[0], s.size[1], s.stride[1], s.vuOrder ? "V-U" : "U-V");
    }
    return line;
}

// The MSCL frame of a layout the driver takes: the luma at the start of its DMA-BUF, the chroma
// right after `rows` luma rows of the same buffer or at the start of its own, one pitch for both.
bool hardwareFrame(const Side& s, uint32_t width, uint32_t height, hyos::mscl::Frame* f) {
    if (s.offset[0] != 0 || s.stride[0] != s.stride[1]) return false;
    f->stride = s.stride[0];
    f->fd[0] = s.fd[0];
    if (s.fd[1] == s.fd[0]) {
        if (s.offset[1] % s.stride[0] != 0) return false;
        f->rows = static_cast<uint32_t>(s.offset[1] / s.stride[0]);
        if (f->rows < height) return false;
        f->format = s.vuOrder ? hyos::mscl::Format::kNv21 : hyos::mscl::Format::kNv12;
    } else {
        if (s.offset[1] != 0) return false;
        f->rows = height;
        f->fd[1] = s.fd[1];
        f->format = s.vuOrder ? hyos::mscl::Format::kNv21M : hyos::mscl::Format::kNv12M;
    }
    f->rect = {0, 0, width, height};
    return true;
}

// The mappings of one buffer for the CPU copy (one or two DMA-BUFs).
struct Mapped {
    void* map[2] = {nullptr, nullptr};
    size_t length[2] = {0, 0};
    int fd[2] = {-1, -1};
    uint8_t* plane[2] = {nullptr, nullptr};
    uint64_t flags = 0;

    bool open(const Side& s, bool write) {
        const int prot = write ? PROT_READ | PROT_WRITE : PROT_READ;
        flags = write ? DMA_BUF_SYNC_WRITE : DMA_BUF_SYNC_READ;
        for (int i = 0; i < 2; ++i) {
            if (i == 1 && s.fd[1] == s.fd[0]) {
                plane[1] = static_cast<uint8_t*>(map[0]) + s.offset[1];
                break;
            }
            length[i] = static_cast<size_t>(s.size[i]);
            map[i] = mmap(nullptr, length[i], prot, MAP_SHARED, s.fd[i], 0);
            if (map[i] == MAP_FAILED) {
                map[i] = nullptr;
                return false;
            }
            fd[i] = s.fd[i];
            plane[i] = static_cast<uint8_t*>(map[i]) + s.offset[i];
            dma_buf_sync sync{DMA_BUF_SYNC_START | flags};
            ioctl(fd[i], DMA_BUF_IOCTL_SYNC, &sync);
        }
        return true;
    }

    ~Mapped() {
        for (int i = 0; i < 2; ++i) {
            if (map[i] == nullptr) continue;
            dma_buf_sync sync{DMA_BUF_SYNC_END | flags};
            ioctl(fd[i], DMA_BUF_IOCTL_SYNC, &sync);
            munmap(map[i], length[i]);
        }
    }
};

bool cpuCopy(const Side& from, const Side& to, uint32_t width, uint32_t height) {
    Mapped in, out;
    if (!in.open(from, false) || !out.open(to, true)) return false;
    for (uint32_t row = 0; row < height; ++row)
        memcpy(out.plane[0] + static_cast<size_t>(row) * to.stride[0], in.plane[0] + static_cast<size_t>(row) * from.stride[0],
               width);
    for (uint32_t row = 0; row < height / 2; ++row) {
        uint8_t* d = out.plane[1] + static_cast<size_t>(row) * to.stride[1];
        const uint8_t* s = in.plane[1] + static_cast<size_t>(row) * from.stride[1];
        if (from.vuOrder == to.vuOrder) {
            memcpy(d, s, width);
            continue;
        }
        for (uint32_t x = 0; x + 1 < width; x += 2) {
            d[x] = s[x + 1];
            d[x + 1] = s[x];
        }
    }
    return true;
}

}  // namespace

// For the service's copyFromIdenticalFormat (service/streambuffer_compat.cpp): copies the `width` x
// `height` frame of `src` into `dst`, both semi-planar 4:2:0 imported gralloc buffers, by their own
// layouts. The chroma order of each side: `srcVu`/`dstVu` 1 for V-U, 0 for U-V (what the reader of
// that buffer expects, which the caller knows from its format), -1 for the mapper's (V-U without
// one). 0 when copied; -1 when a layout is not known or not that, or the copy failed (the caller
// then runs the core's own copy). /data/vendor/camera/hyos_mscl_software keeps it on the CPU.
extern "C" __attribute__((visibility("default"))) int hyos_micam_yuv_copy(const native_handle_t* src,
                                                                         const native_handle_t* dst, uint32_t width,
                                                                         uint32_t height, int srcVu, int dstVu) {
    if (width < 2 || height < 2 || (width & 1) || (height & 1)) return -1;
    Side from, to;
    const bool known = describe(src, width, height, &from) && describe(dst, width, height, &to);
    if (known) {
        if (srcVu >= 0) from.vuOrder = srcVu != 0;
        if (dstVu >= 0) to.vuOrder = dstVu != 0;
    }
    if (!known) {
        // Each distinct pair of unknown layouts is logged once (a few).
        std::string key;
        for (const native_handle_t* h : {src, dst}) {
            YuvPlanes p;
            const bool ok = h != nullptr && hyos::micam::yuvPlanesOf(h, &p);
            char line[240];
            snprintf(line, sizeof(line),
                     "%s %d fds (%" PRIu64 ", %" PRIu64 " bytes), %d ints, mapper %s: luma +%" PRId64 " pitch %u, chroma +%" PRId64
                     " pitch %u, %s",
                     h == src ? "source" : "; destination", h ? h->numFds : -1, h && h->numFds > 0 ? fdSize(h->data[0]) : 0,
                     h && h->numFds > 1 ? fdSize(h->data[1]) : 0, h ? h->numInts : -1, ok ? "layout" : "no layout",
                     p.lumaOffset, p.lumaStride, p.chromaOffset, p.chromaStride, p.vuOrder ? "V-U" : "U-V");
            key += line;
        }
        static std::mutex lock;
        static std::set<std::string> seen;
        std::lock_guard guard(lock);
        if (seen.size() < 8 && seen.insert(key).second)
            ALOGI("%ux%u copy: layout not known, the core copies: %s", width, height, key.c_str());
        return -1;
    }
    // Each distinct pair of layouts is logged once (a few).
    {
        static std::mutex lock;
        static std::set<std::string> seen;
        const std::string key = text(from) + " -> " + text(to);
        std::lock_guard guard(lock);
        if (seen.size() < 8 && seen.insert(key).second) ALOGI("%ux%u copy: %s", width, height, key.c_str());
    }
    const auto start = std::chrono::steady_clock::now();
    bool hardware = false;
    hyos::mscl::Frame in, out;
    if (!hyos::mscl::softwareForced() && hardwareFrame(from, width, height, &in) && hardwareFrame(to, width, height, &out) &&
        from.fd[0] != to.fd[0]) {
        hardware = hyos::mscl::scale(in, out, 200);
        static std::atomic<int> refused{0};
        if (!hardware && refused++ < 4) ALOGI("%ux%u copy: MSCL refused, CPU copy", width, height);
    }
    if (!hardware && !cpuCopy(from, to, width, height)) return -1;
    static std::atomic<int64_t> us[2];
    static std::atomic<int> copies[2];
    const int k = hardware ? 1 : 0;
    const int64_t total = us[k] += std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now() - start).count();
    const int n = ++copies[k];
    if (n == 1) ALOGI("%ux%u copy on the %s: %" PRId64 " us", width, height, hardware ? "MSCL" : "CPU", total);
    if (n % 300 == 0) {
        us[k] -= total;
        ALOGI("%ux%u copies: %" PRId64 " us each on the %s (last 300)", width, height, total / 300, hardware ? "MSCL" : "CPU");
    }
    return 0;
}
