// HyOS990: device test of our MSCL client (src/hwscaler.h). Allocates linear DMA-BUFs (BLOB
// AHardwareBuffers), fills a YUV pattern, runs the hardware scaler and compares it with a CPU
// reference (box-sampled at the destination pixel centres), and times it against a CPU copy.
// Cases: 4032x3024 NV21 -> 1440x1080 NV21 (the MIVI app preview), a centered 4x crop -> 1920x1080
// (the zoom past the ISP crop), 4032x3024 NV21 -> NV12M at 1:1 (the copy of the second YUV stream
// and the recording format). Usage: hyos_mscl_test [iterations]. By At30c, GPL-3.0-or-later.
#include <android/hardware_buffer.h>
#include <cutils/native_handle.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "../src/hwscaler.h"

extern "C" const native_handle_t* AHardwareBuffer_getNativeHandle(const AHardwareBuffer* buffer);

using namespace hyos::mscl;

namespace {

struct Buffer {
    AHardwareBuffer* hb = nullptr;
    int fd = -1;
    uint8_t* data = nullptr;
    uint32_t bytes = 0;

    bool allocate(uint32_t size) {
        AHardwareBuffer_Desc d = {};
        d.width = size;
        d.height = 1;
        d.layers = 1;
        d.format = AHARDWAREBUFFER_FORMAT_BLOB;
        d.usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN | AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
        if (AHardwareBuffer_allocate(&d, &hb) != 0) return false;
        const native_handle_t* h = AHardwareBuffer_getNativeHandle(hb);
        fd = h != nullptr && h->numFds > 0 ? h->data[0] : -1;
        void* p = nullptr;
        if (fd < 0 || AHardwareBuffer_lock(hb, d.usage, -1, nullptr, &p) != 0) return false;
        data = static_cast<uint8_t*>(p);
        bytes = size;
        return true;
    }
    void sync(uint64_t flags) const {
        dma_buf_sync s = {flags};
        ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
    }
    ~Buffer() {
        if (hb == nullptr) return;
        if (data != nullptr) AHardwareBuffer_unlock(hb, nullptr);
        AHardwareBuffer_release(hb);
    }
};

// Smooth pattern (gradients and a low-frequency wave), so sampling differences stay small.
uint8_t lumaAt(uint32_t x, uint32_t y) {
    return static_cast<uint8_t>(64 + (x * 96 / 4032) + (y * 64 / 3024) + 20 * std::sin(x / 180.0) * std::cos(y / 140.0));
}
uint8_t uAt(uint32_t x, uint32_t y) { return static_cast<uint8_t>(80 + x * 90 / 2016); }
uint8_t vAt(uint32_t x, uint32_t y) { return static_cast<uint8_t>(170 - y * 90 / 1512); }

void fillNv21(uint8_t* p, uint32_t w, uint32_t h) {
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) p[y * w + x] = lumaAt(x, y);
    uint8_t* uv = p + w * h;
    for (uint32_t y = 0; y < h / 2; ++y)
        for (uint32_t x = 0; x < w / 2; ++x) {
            uv[y * w + 2 * x] = vAt(x, y);
            uv[y * w + 2 * x + 1] = uAt(x, y);
        }
}

// Mean absolute error of the destination luma and chroma against the pattern sampled at the
// destination pixel centres of the source rect.
void compare(const char* name, const uint8_t* y, const uint8_t* uv, bool uFirst, uint32_t stride, const Rect& src,
             const Rect& dst, double& errY, double& errC) {
    double sy = 0, sc = 0;
    uint64_t ny = 0, nc = 0;
    for (uint32_t j = 4; j + 4 < dst.h; j += 3)
        for (uint32_t i = 4; i + 4 < dst.w; i += 3) {
            const uint32_t sx = src.x + static_cast<uint32_t>((i + 0.5) * src.w / dst.w);
            const uint32_t sy2 = src.y + static_cast<uint32_t>((j + 0.5) * src.h / dst.h);
            sy += std::abs(int(y[(dst.y + j) * stride + dst.x + i]) - int(lumaAt(sx, sy2)));
            ++ny;
        }
    for (uint32_t j = 2; j + 2 < dst.h / 2; j += 3)
        for (uint32_t i = 2; i + 2 < dst.w / 2; i += 3) {
            const uint32_t sx = (src.x + static_cast<uint32_t>((2 * i + 1.0) * src.w / dst.w)) / 2;
            const uint32_t sy2 = (src.y + static_cast<uint32_t>((2 * j + 1.0) * src.h / dst.h)) / 2;
            const uint8_t* px = uv + (dst.y / 2 + j) * stride + dst.x + 2 * i;
            const int u = uFirst ? px[0] : px[1], v = uFirst ? px[1] : px[0];
            sc += std::abs(u - int(uAt(sx, sy2))) + std::abs(v - int(vAt(sx, sy2)));
            nc += 2;
        }
    errY = sy / ny;
    errC = sc / nc;
    printf("%s: mean error luma %.2f, chroma %.2f\n", name, errY, errC);
}

template <typename F>
double timeMs(int iterations, F&& f) {
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < iterations; ++i) f();
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / iterations;
}

}  // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const int iterations = argc > 1 ? atoi(argv[1]) : 30;
    constexpr uint32_t W = 4032, H = 3024;
    Buffer src, preview, zoom, luma, chroma;
    if (!src.allocate(W * H * 3 / 2) || !preview.allocate(1440 * 1080 * 3 / 2) || !zoom.allocate(1920 * 1080 * 3 / 2) ||
        !luma.allocate(W * H) || !chroma.allocate(W * H / 2)) {
        printf("FAIL: allocation\n");
        return 1;
    }
    src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
    fillNv21(src.data, W, H);
    src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
    bool ok = true;
    double ey, ec;

    Frame s;
    s.format = Format::kNv21;
    s.stride = W;
    s.rows = H;
    s.fd[0] = src.fd;
    s.rect = {0, 0, W, H};

    // 1. Preview: the whole 4:3 frame into 1440x1080.
    Frame d;
    d.format = Format::kNv21;
    d.stride = 1440;
    d.rows = 1080;
    d.fd[0] = preview.fd;
    d.rect = {0, 0, 1440, 1080};
    if (!scale(s, d)) {
        printf("FAIL: preview scale refused\n");
        return 1;
    }
    preview.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    compare("4032x3024 -> 1440x1080", preview.data, preview.data + 1440 * 1080, false, 1440, s.rect, d.rect, ey, ec);
    preview.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    ok = ok && ey < 6 && ec < 6;
    printf("  hardware %.2f ms per frame\n", timeMs(iterations, [&] { scale(s, d); }));

    // 2. Zoom: a centered 4x 16:9 crop into 1920x1080.
    Frame sz = s;
    sz.rect = {(W - 1008) / 2, (H - 568) / 2 & ~1u, 1008, 568};
    Frame dz = d;
    dz.stride = 1920;
    dz.rows = 1080;
    dz.fd[0] = zoom.fd;
    dz.rect = {0, 0, 1920, 1080};
    if (!scale(sz, dz)) {
        printf("FAIL: zoom scale refused\n");
        return 1;
    }
    zoom.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    compare("4x crop -> 1920x1080", zoom.data, zoom.data + 1920 * 1080, false, 1920, sz.rect, dz.rect, ey, ec);
    zoom.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    ok = ok && ey < 6 && ec < 6;
    printf("  hardware %.2f ms per frame\n", timeMs(iterations, [&] { scale(sz, dz); }));
    // Alternating crops (a pinch zoom): every call restarts the queues.
    int n = 0;
    printf("  changing crop: %.2f ms per frame\n", timeMs(iterations, [&] {
               Frame c = sz;
               const uint32_t w = 1008 + 16 * (n++ % 8);
               c.rect = {(W - w) / 2 & ~1u, (H - w * 9 / 16) / 2 & ~1u, w, w * 9 / 16 & ~1u};
               scale(c, dz);
           }));

    // 3. 1:1 copy into the two-buffer NV12M layout (chroma order converted).
    Frame dm;
    dm.format = Format::kNv12M;
    dm.stride = W;
    dm.rows = H;
    dm.fd[0] = luma.fd;
    dm.fd[1] = chroma.fd;
    dm.rect = {0, 0, W, H};
    if (!scale(s, dm)) {
        printf("FAIL: NV12M copy refused\n");
        return 1;
    }
    luma.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    chroma.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    compare("4032x3024 NV21 -> NV12M", luma.data, chroma.data, true, W, s.rect, dm.rect, ey, ec);
    const bool exactLuma = memcmp(luma.data, src.data, W * H) == 0;
    printf("  luma %s\n", exactLuma ? "identical to the source" : "differs from the source");
    luma.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    chroma.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    ok = ok && ey < 1 && ec < 1;
    printf("  hardware %.2f ms per frame\n", timeMs(iterations, [&] { scale(s, dm); }));
    printf("  CPU memcpy of the same frame %.2f ms\n", timeMs(iterations, [&] {
               memcpy(luma.data, src.data, W * H);
               memcpy(chroma.data, src.data + W * H, W * H / 2);
           }));

    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
