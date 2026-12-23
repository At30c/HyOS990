// HyOS990: device test of our MSCL client (src/hwscaler.h). Allocates linear DMA-BUFs (BLOB
// AHardwareBuffers), fills a YUV pattern, runs the hardware scaler and compares it with a CPU
// reference (box-sampled at the destination pixel centres), and times it against a CPU copy.
// Cases: 4032x3024 NV21 -> 1440x1080 NV21 (the MIVI app preview), a centered 4x crop -> 1920x1080
// (the zoom past the ISP crop), 4032x3024 NV21 -> NV12M at 1:1 (the copy of the second YUV stream
// and the recording format), and the photo steps (photoSteps): NV21 -> NV12 in place, the
// left-right and top-bottom mirrors, byte for byte against the CPU. Usage: hyos_mscl_test
// [iterations]. By At30c, GPL-3.0-or-later.
#include <android/hardware_buffer.h>
#include <cutils/native_handle.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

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

// The source pixel the destination pixel (x, y) of a mirror of a w x h picture comes from.
inline uint32_t mirroredX(uint32_t x, uint32_t w, Flip f) { return f == Flip::kHorizontal ? w - 1 - x : x; }
inline uint32_t mirroredY(uint32_t y, uint32_t h, Flip f) { return f == Flip::kVertical ? h - 1 - y : y; }

// Bytes of the mirror of the w x h picture at the top left of `in` (stride and luma rows of the
// buffer) that differ from `out`; the chroma moves by pairs.
uint64_t mirrorErrors(const uint8_t* in, const uint8_t* out, uint32_t stride, uint32_t rows, uint32_t w, uint32_t h,
                      Flip f) {
    uint64_t bad = 0;
    for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
            bad += out[y * stride + x] != in[mirroredY(y, h, f) * stride + mirroredX(x, w, f)];
    const uint8_t* inUv = in + stride * rows;
    const uint8_t* outUv = out + stride * rows;
    for (uint32_t y = 0; y < h / 2; ++y)
        for (uint32_t x = 0; x < w / 2; ++x) {
            const uint32_t sx = mirroredX(x, w / 2, f), sy = mirroredY(y, h / 2, f);
            bad += outUv[y * stride + 2 * x] != inUv[sy * stride + 2 * sx];
            bad += outUv[y * stride + 2 * x + 1] != inUv[sy * stride + 2 * sx + 1];
        }
    return bad;
}

// The photo steps moved to the MSCL on 22/12/2026: the NV21 to NV12 swap of a photo frame in place
// (src/gralloc.cpp swapChroma, the same DMA-BUF in and out at 1:1) and the front camera mirror into
// another buffer (service/swflip_compat.cpp), each checked byte for byte against the CPU and timed.
// Last, for information only: whether the MSCL mirrors inside the rect or across the whole buffer
// when the picture does not fill it (service/scaler.cpp mirrorImage refuses that case until known).
bool photoSteps(Buffer& src, int iterations) {
    constexpr uint32_t W = 4032, H = 3024;
    constexpr uint32_t frameBytes = W * H * 3 / 2;
    bool ok = true;
    std::vector<uint8_t> before(frameBytes);
    src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    memcpy(before.data(), src.data, frameBytes);
    src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);

    // 4. Chroma swap in place.
    Frame nv21;
    nv21.format = Format::kNv21;
    nv21.stride = W;
    nv21.rows = H;
    nv21.fd[0] = src.fd;
    nv21.rect = {0, 0, W, H};
    Frame nv12 = nv21;
    nv12.format = Format::kNv12;
    if (!scale(nv21, nv12, 500)) {
        printf("FAIL: in-place NV21 -> NV12 refused\n");
        return false;
    }
    src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    uint64_t bad = memcmp(src.data, before.data(), W * H) != 0;
    for (uint32_t i = W * H; i + 1 < frameBytes; i += 2)
        bad += src.data[i] != before[i + 1] || src.data[i + 1] != before[i];
    src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    printf("4032x3024 NV21 -> NV12 in place: %s\n", bad == 0 ? "identical to the CPU swap" : "DIFFERS from the CPU swap");
    if (bad != 0) printf("  %llu chroma pairs (or the luma) differ\n", static_cast<unsigned long long>(bad));
    ok = ok && bad == 0;
    // An even number of passes leaves the buffer as it was (each pass swaps back).
    const int passes = (iterations + 1) & ~1;
    printf("  hardware %.2f ms per frame\n", timeMs(passes, [&] { scale(nv21, nv12, 500); }));
    printf("  CPU swap %.2f ms per frame\n", timeMs(passes, [&] {
               src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW);
               auto* words = reinterpret_cast<uint64_t*>(src.data + W * H);
               for (size_t i = 0; i < W * H / 2 / sizeof(uint64_t); ++i) {
                   const uint64_t x = words[i];
                   words[i] = ((x & 0x00ff00ff00ff00ffULL) << 8) | ((x >> 8) & 0x00ff00ff00ff00ffULL);
               }
               src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW);
           }));

    // 5, 6. Mirror into another buffer.
    Buffer flipped;
    if (!flipped.allocate(frameBytes)) {
        printf("FAIL: allocation\n");
        return false;
    }
    src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    memcpy(before.data(), src.data, frameBytes);
    src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    Frame out = nv21;
    out.fd[0] = flipped.fd;
    for (Flip f : {Flip::kHorizontal, Flip::kVertical}) {
        const char* name = f == Flip::kHorizontal ? "left-right" : "top-bottom";
        if (!mirror(nv21, out, f, 500)) {
            printf("FAIL: %s mirror refused\n", name);
            return false;
        }
        flipped.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
        bad = mirrorErrors(before.data(), flipped.data, W, H, W, H, f);
        flipped.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
        printf("4032x3024 mirror %s: %s\n", name, bad == 0 ? "identical to the CPU mirror" : "DIFFERS from the CPU mirror");
        if (bad != 0) printf("  %llu bytes differ\n", static_cast<unsigned long long>(bad));
        ok = ok && bad == 0;
        printf("  hardware %.2f ms per frame\n", timeMs(iterations, [&] { mirror(nv21, out, f, 500); }));
    }
    // The same buffer in and out is refused (a mirror cannot run in place).
    const bool refused = !mirror(nv21, nv21, Flip::kHorizontal, 500);
    printf("mirror in place: %s\n", refused ? "refused" : "NOT refused");
    ok = ok && refused;

    // 6b. Plain 1:1 copy into another buffer (miCopyBuffer between the photo nodes, service/copy_compat.cpp).
    if (!scale(nv21, out, 500)) {
        printf("FAIL: 1:1 copy refused\n");
        return false;
    }
    flipped.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
    bad = memcmp(flipped.data, before.data(), frameBytes) != 0;
    flipped.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
    printf("4032x3024 copy: %s\n", bad == 0 ? "identical to the source" : "DIFFERS from the source");
    ok = ok && bad == 0;
    printf("  hardware %.2f ms per frame\n", timeMs(iterations, [&] { scale(nv21, out, 500); }));
    printf("  CPU memcpy %.2f ms per frame\n", timeMs(iterations, [&] {
               src.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
               flipped.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
               memcpy(flipped.data, src.data, frameBytes);
               flipped.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
               src.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
           }));

    // 7. Information: a picture narrower (left-right) or shorter (top-bottom) than the buffer.
    for (Flip f : {Flip::kHorizontal, Flip::kVertical}) {
        const uint32_t w = f == Flip::kHorizontal ? W - 64 : W, h = f == Flip::kVertical ? H - 64 : H;
        Frame in = nv21, to = out;
        in.rect = to.rect = {0, 0, w, h};
        flipped.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_WRITE);
        memset(flipped.data, 0, frameBytes);
        flipped.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_WRITE);
        if (!mirror(in, to, f, 500)) {
            printf("info: %s mirror of a %ux%u picture refused\n", f == Flip::kHorizontal ? "left-right" : "top-bottom", w, h);
            continue;
        }
        flipped.sync(DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
        const uint64_t inside = mirrorErrors(before.data(), flipped.data, W, H, w, h, f);
        flipped.sync(DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
        printf("info: %s mirror of a %ux%u picture in a %ux%u buffer: %s\n",
               f == Flip::kHorizontal ? "left-right" : "top-bottom", w, h, W, H,
               inside == 0 ? "inside the rect" : "not inside the rect (across the buffer or otherwise)");
    }
    return ok;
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

    ok = photoSteps(src, iterations) && ok;

    printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
