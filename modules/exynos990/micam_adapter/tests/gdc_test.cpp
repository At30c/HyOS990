// HyOS990: device test of our GDC client (src/hwgdc.h). Allocates linear DMA-BUFs (BLOB
// AHardwareBuffers), fills a textured NV12 frame and measures what the hardware does with a grid:
// - the zero grid against the source (luma and chroma differences);
// - constant displacements in x and in y: the picture shift each gives, found by a SAD search
//   with a parabolic sub-pixel fit, hence the hardware units per pixel and the sign;
// - a ramp (dx growing with the grid column): the shift near a quarter and three quarters of the
//   width, which places the grid columns on the picture;
// - the time of a full-size job against a CPU copy.
// Usage: hyos_gdc_test [width height [iterations]] (default 4032 3024 10). By At30c, GPL-3.0-or-later.
#include <android/hardware_buffer.h>
#include <cutils/native_handle.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/hwgdc.h"

extern "C" const native_handle_t* AHardwareBuffer_getNativeHandle(const AHardwareBuffer* buffer);

using namespace hyos::gdc;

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
    ~Buffer() {
        if (hb == nullptr) return;
        if (data != nullptr) AHardwareBuffer_unlock(hb, nullptr);
        AHardwareBuffer_release(hb);
    }
};

uint32_t hash(uint32_t x, uint32_t y) {
    uint32_t h = x * 374761393u + y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

// Smooth value noise (random values every `cell` pixels, bilinear in between), so the shift estimate below,
// linear in the gradients, holds over a couple of pixels.
double valueNoise(uint32_t x, uint32_t y, uint32_t cell, uint32_t seed) {
    const uint32_t cx = x / cell, cy = y / cell;
    const double fx = static_cast<double>(x % cell) / cell, fy = static_cast<double>(y % cell) / cell;
    auto v = [&](uint32_t a, uint32_t b) { return static_cast<double>(hash(a + seed, b) % 256); };
    const double top = v(cx, cy) * (1 - fx) + v(cx + 1, cy) * fx;
    const double bottom = v(cx, cy + 1) * (1 - fx) + v(cx + 1, cy + 1) * fx;
    return top * (1 - fy) + bottom * fy;
}

// Texture: value noise at 6 and 24 pixels and a slow gradient.
void fill(uint8_t* p, uint32_t w, uint32_t h) {
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const double v = 20 + 0.45 * valueNoise(x, y, 6, 1) + 0.3 * valueNoise(x, y, 24, 7) + 40.0 * x / w;
            p[y * w + x] = static_cast<uint8_t>(v > 255 ? 255 : v);
        }
    }
    uint8_t* c = p + w * h;
    for (uint32_t y = 0; y < h / 2; ++y) {
        for (uint32_t x = 0; x < w; ++x) c[y * w + x] = static_cast<uint8_t>(64 + hash(x / 4 + 99, y / 2) % 128);
    }
}

// Mean absolute luma difference of dst(x, y) against src(x + sx, y + sy) over the central half.
double sad(const uint8_t* src, const uint8_t* dst, uint32_t w, uint32_t h, int sx, int sy, uint32_t cx, uint32_t cy,
           uint32_t half) {
    uint64_t total = 0, n = 0;
    for (uint32_t y = cy - half; y < cy + half; y += 2) {
        for (uint32_t x = cx - half; x < cx + half; x += 2) {
            const int xs = static_cast<int>(x) + sx, ys = static_cast<int>(y) + sy;
            if (xs < 0 || ys < 0 || xs >= static_cast<int>(w) || ys >= static_cast<int>(h)) continue;
            total += static_cast<uint64_t>(std::abs(static_cast<int>(dst[y * w + x]) - src[ys * w + xs]));
            ++n;
        }
    }
    return n ? static_cast<double>(total) / n : 1e9;
}

struct Shift {
    double x = 0, y = 0, residual = 0;
};

// The shift (src offset) that best explains dst around (cx, cy), searched within +-range pixels.
Shift measure(const uint8_t* src, const uint8_t* dst, uint32_t w, uint32_t h, uint32_t cx, uint32_t cy, int range) {
    const uint32_t half = 128;
    int bx = 0, by = 0;
    double best = 1e18;
    for (int sy = -range; sy <= range; ++sy) {
        for (int sx = -range; sx <= range; ++sx) {
            const double s = sad(src, dst, w, h, sx, sy, cx, cy, 48);
            if (s < best) best = s, bx = sx, by = sy;
        }
    }
    // Sub-pixel part by one Lucas-Kanade step on the luma gradients of the source (valid within half a
    // pixel of the integer match; a SAD parabola fails when the integer match is exact).
    double gxx = 0, gxy = 0, gyy = 0, ex = 0, ey = 0;
    for (uint32_t y = cy - half; y < cy + half; ++y) {
        for (uint32_t x = cx - half; x < cx + half; ++x) {
            const int xs = static_cast<int>(x) + bx, ys = static_cast<int>(y) + by;
            if (xs < 1 || ys < 1 || xs + 1 >= static_cast<int>(w) || ys + 1 >= static_cast<int>(h)) continue;
            const double gx = 0.5 * (src[ys * w + xs + 1] - src[ys * w + xs - 1]);
            const double gy = 0.5 * (src[(ys + 1) * w + xs] - src[(ys - 1) * w + xs]);
            const double e = static_cast<double>(dst[y * w + x]) - src[ys * w + xs];
            gxx += gx * gx, gxy += gx * gy, gyy += gy * gy, ex += e * gx, ey += e * gy;
        }
    }
    const double det = gxx * gyy - gxy * gxy;
    Shift s;
    s.x = bx + (det > 1e-9 ? (gyy * ex - gxy * ey) / det : 0.0);
    s.y = by + (det > 1e-9 ? (gxx * ey - gxy * ex) / det : 0.0);
    s.residual = sad(src, dst, w, h, bx, by, cx, cy, half);
    return s;
}

double meanDiff(const uint8_t* a, const uint8_t* b, size_t n, int* worst) {
    uint64_t total = 0;
    int m = 0;
    for (size_t i = 0; i < n; ++i) {
        const int d = std::abs(static_cast<int>(a[i]) - b[i]);
        total += static_cast<uint64_t>(d);
        if (d > m) m = d;
    }
    if (worst != nullptr) *worst = m;
    return static_cast<double>(total) / n;
}

}  // namespace

int main(int argc, char** argv) {
    const uint32_t w = argc > 2 ? static_cast<uint32_t>(atoi(argv[1])) : 4032;
    const uint32_t h = argc > 2 ? static_cast<uint32_t>(atoi(argv[2])) : 3024;
    const int iterations = argc > 3 ? atoi(argv[3]) : 10;
    const uint32_t bytes = w * h * 3 / 2;
    Buffer src, dst;
    if (!src.allocate(bytes) || !dst.allocate(bytes)) {
        printf("FAIL: allocate %u bytes\n", bytes);
        return 1;
    }
    fill(src.data, w, h);
    const Frame in = {Format::kNv12, w, h, src.fd};
    const Frame out = {Format::kNv12, w, h, dst.fd};
    int failures = 0;

    // 1. The zero grid.
    Grid zero;
    memset(dst.data, 0, bytes);
    if (!warp(in, out, zero)) {
        printf("FAIL: zero grid refused (logcat -s HyosGdc)\n");
        return 1;
    }
    int worstY = 0, worstC = 0;
    const double dY = meanDiff(src.data, dst.data, static_cast<size_t>(w) * h, &worstY);
    const double dC = meanDiff(src.data + w * h, dst.data + w * h, static_cast<size_t>(w) * h / 2, &worstC);
    const Shift s0 = measure(src.data, dst.data, w, h, w / 2, h / 2, 6);
    printf("zero grid: luma mean diff %.3f (max %d), chroma %.3f (max %d), shift %.3f, %.3f\n", dY, worstY, dC, worstC,
           s0.x, s0.y);

    // 2. Constant displacements.
    const int values[] = {256, 4096, 65536, 1048576, 4194303, -1048576};
    for (int v : values) {
        for (int axis = 0; axis < 2; ++axis) {
            Grid g;
            for (int i = 0; i < kGridY; ++i)
                for (int j = 0; j < kGridX; ++j) (axis == 0 ? g.dx : g.dy)[i][j] = v;
            if (!warp(in, out, g)) {
                printf("FAIL: d%c %d refused\n", axis == 0 ? 'x' : 'y', v);
                ++failures;
                continue;
            }
            const Shift s = measure(src.data, dst.data, w, h, w / 2, h / 2, 40);
            printf("d%c = %8d: picture shift %+8.3f, %+8.3f px (residual %.2f)\n", axis == 0 ? 'x' : 'y', v, s.x, s.y,
                   s.residual);
        }
    }

    // 3. A ramp in x: dx = 64 x column.
    {
        Grid g;
        for (int i = 0; i < kGridY; ++i)
            for (int j = 0; j < kGridX; ++j) g.dx[i][j] = 64 * j;
        if (warp(in, out, g)) {
            // Profile: the measured shift against 64 units x (32 x / w), in pixels (units x w / 2^22).
            for (int q = 1; q < 16; ++q) {
                const uint32_t x = w * q / 16;
                const Shift s = measure(src.data, dst.data, w, h, x, h / 2, 12);
                const double column = 32.0 * x / w, expected = 64.0 * column * w / 4194304.0;
                printf("ramp dx = 64 x column: x %4u (column %5.2f) shift %+7.3f, %+7.3f (residual %.2f), linear grid gives %+7.3f\n",
                       x, column, s.x, s.y, s.residual, expected);
            }
        } else {
            printf("FAIL: ramp refused\n");
            ++failures;
        }
    }

    // 4. Time of a full job against a CPU copy.
    auto now = [] { return std::chrono::steady_clock::now(); };
    auto t0 = now();
    int done = 0;
    for (int k = 0; k < iterations; ++k) done += warp(in, out, zero) ? 1 : 0;
    const double hw = std::chrono::duration<double, std::milli>(now() - t0).count() / (iterations > 0 ? iterations : 1);
    t0 = now();
    for (int k = 0; k < iterations; ++k) memcpy(dst.data, src.data, bytes);
    const double cpu = std::chrono::duration<double, std::milli>(now() - t0).count() / (iterations > 0 ? iterations : 1);
    printf("%ux%u: GDC %.2f ms per job (%d/%d), CPU copy %.2f ms\n", w, h, hw, done, iterations, cpu);
    printf("%s\n", failures == 0 && done == iterations ? "DONE" : "FAIL");
    return failures == 0 && done == iterations ? 0 : 1;
}
