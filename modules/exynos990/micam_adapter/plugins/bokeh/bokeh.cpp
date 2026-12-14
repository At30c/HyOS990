// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: depth-of-field rendering (see bokeh.h). By At30c, GPL-3.0-or-later.
#include "bokeh.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace hyos::bokeh {
namespace {

constexpr int kGather = 16;  // largest circle radius in the reduced layer, pixels

struct Rgb {
    float r, g, b;
};

// sRGB-like display gamma (2.2) to linear light and back.
struct Gamma {
    float lin[256];
    Gamma() {
        for (int i = 0; i < 256; ++i) lin[i] = std::pow(i / 255.0f, 2.2f);
    }
};
const Gamma& gamma() {
    static const Gamma g;
    return g;
}
inline uint8_t toByte(float v) {
    return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}
inline float encode(float linear) {
    return 255.0f * std::pow(std::clamp(linear, 0.0f, 1.0f), 1 / 2.2f);
}

// Full-range BT.601.
inline Rgb yuvToRgb(float y, float u, float v) {
    u -= 128, v -= 128;
    return {y + 1.402f * v, y - 0.344136f * u - 0.714136f * v, y + 1.772f * u};
}

inline float smoothstep(float a, float b, float x) {
    float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// The inverse depth at frame fractions (fx, fy), bilinear over the valid neighbours; 0 when none.
float depthAt(const Depth& d, float fx, float fy) {
    float x = fx * d.width - 0.5f, y = fy * d.height - 0.5f;
    int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    float ax = x - x0, ay = y - y0;
    float sum = 0, wsum = 0;
    for (int j = 0; j < 2; ++j)
        for (int i = 0; i < 2; ++i) {
            int xi = std::clamp(x0 + i, 0, d.width - 1), yj = std::clamp(y0 + j, 0, d.height - 1);
            float v = d.data[static_cast<size_t>(yj) * d.stride + xi];
            if (!(v > 0)) continue;
            float w = (i ? ax : 1 - ax) * (j ? ay : 1 - ay) + 1e-4f;
            sum += w * v, wsum += w;
        }
    return wsum > 0 ? sum / wsum : 0;
}

// The median of the valid depth samples in a window around the focus point.
float focusDepth(const Depth& d, float fx, float fy) {
    std::vector<float> v;
    int cx = static_cast<int>(fx * d.width), cy = static_cast<int>(fy * d.height);
    int r = std::max(1, std::min(d.width, d.height) / 50);
    for (int y = std::max(0, cy - r); y <= std::min(d.height - 1, cy + r); ++y)
        for (int x = std::max(0, cx - r); x <= std::min(d.width - 1, cx + r); ++x) {
            float s = d.data[static_cast<size_t>(y) * d.stride + x];
            if (s > 0) v.push_back(s);
        }
    if (v.empty()) return 0;
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

template <typename F>
void parallelRows(int rows, int threads, F f) {
    threads = std::clamp(threads, 1, 32);
    std::vector<std::thread> pool;
    for (int t = 0; t < threads; ++t)
        pool.emplace_back([&, t] {
            for (int r = t; r < rows; r += threads) f(r);
        });
    for (auto& th : pool) th.join();
}

}  // namespace

bool render(const Yuv& in, const Depth& depth, const Params& p, const Yuv& out, Stats* stats) {
    const auto start = std::chrono::steady_clock::now();
    const int W = in.width & ~1, H = in.height & ~1;
    if (!in.y || !in.uv || !out.y || !out.uv || W < 16 || H < 16 || out.width < W || out.height < H || !depth.data ||
        depth.width < 1 || depth.height < 1 || depth.stride < depth.width || !(p.fNumber > 0))
        return false;
    const float nf = p.focusInverseDepth > 0 ? p.focusInverseDepth : focusDepth(depth, p.focusX, p.focusY);
    if (!(nf > 0)) return false;
    const float k = p.strength / p.fNumber * W, cap = p.maxRadius * W;
    // Signed circle radius in full-size pixels: positive in front of the focus, negative behind.
    auto circle = [&](float n) { return n > 0 ? std::clamp(k * (n - nf), -cap, cap) : 0.0f; };
    const Gamma& g = gamma();
    const int iu = in.vu ? 1 : 0, iv = in.vu ? 0 : 1, ou = out.vu ? 1 : 0, ov = out.vu ? 0 : 1;

    // Largest circle in the frame (on a coarse grid), then the reduction.
    float maxC = 0;
    for (int j = 0; j < 64; ++j)
        for (int i = 0; i < 64; ++i)
            maxC = std::max(maxC, std::fabs(circle(depthAt(depth, (i + 0.5f) / 64, (j + 0.5f) / 64))));
    const int s = std::clamp(static_cast<int>(std::ceil(maxC / kGather)), 2, 32);
    if (stats) stats->focusInverseDepth = nf, stats->maxRadiusPixels = maxC, stats->scale = s;

    const bool inPlace = in.y == out.y;
    if (maxC < 0.75f) {  // nothing to blur
        if (!inPlace)
            for (int y = 0; y < H; ++y) {
                std::copy_n(in.y + static_cast<size_t>(y) * in.yStride, W, out.y + static_cast<size_t>(y) * out.yStride);
                if (!(y & 1)) {
                    const uint8_t* a = in.uv + static_cast<size_t>(y / 2) * in.uvStride;
                    uint8_t* b = out.uv + static_cast<size_t>(y / 2) * out.uvStride;
                    for (int x = 0; x < W; x += 2) b[x + ou] = a[x + iu], b[x + ov] = a[x + iv];
                }
            }
        if (stats) stats->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return true;
    }

    // 1. The reduced layer: linear light with the highlight boost, inverse depth and circle (in
    // reduced pixels) at each block's centre.
    const int lw = (W + s - 1) / s, lh = (H + s - 1) / s;
    std::vector<Rgb> low(static_cast<size_t>(lw) * lh), blurred(low.size());
    std::vector<float> lowN(low.size()), lowC(low.size());
    parallelRows(lh, p.threads, [&](int ly) {
        for (int lx = 0; lx < lw; ++lx) {
            Rgb acc{0, 0, 0};
            int count = 0;
            for (int y = ly * s; y < std::min(H, ly * s + s); ++y) {
                const uint8_t* yr = in.y + static_cast<size_t>(y) * in.yStride;
                const uint8_t* cr = in.uv + static_cast<size_t>(y / 2) * in.uvStride;
                for (int x = lx * s; x < std::min(W, lx * s + s); ++x) {
                    const uint8_t* c = cr + (x & ~1);
                    Rgb v = yuvToRgb(yr[x], c[iu], c[iv]);
                    float hi = std::max({v.r, v.g, v.b});
                    float boost = 1 + p.highlightBoost * smoothstep(235, 254, hi);
                    acc.r += boost * g.lin[toByte(v.r)];
                    acc.g += boost * g.lin[toByte(v.g)];
                    acc.b += boost * g.lin[toByte(v.b)];
                    ++count;
                }
            }
            const size_t i = static_cast<size_t>(ly) * lw + lx;
            low[i] = {acc.r / count, acc.g / count, acc.b / count};
            float n = depthAt(depth, (lx + 0.5f) * s / W, (ly + 0.5f) * s / H);
            lowN[i] = n;
            lowC[i] = circle(n) / s;
        }
    });

    // 2. Scatter-as-gather over a disc.
    struct Tap {
        int dx, dy;
        float dist;
    };
    std::vector<Tap> taps;
    const int R = static_cast<int>(std::ceil(maxC / s)) + 1;
    for (int dy = -R; dy <= R; ++dy)
        for (int dx = -R; dx <= R; ++dx) {
            float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
            if (dist <= R + 0.5f) taps.push_back({dx, dy, dist});
        }
    parallelRows(lh, p.threads, [&](int ly) {
        for (int lx = 0; lx < lw; ++lx) {
            const size_t pi = static_cast<size_t>(ly) * lw + lx;
            const float np = lowN[pi], cp = std::fabs(lowC[pi]);
            // Farther than the receiver: a clear step in inverse depth.
            const float farther = np > 0 ? np - std::max(0.02f * np, 0.004f) : -1;
            Rgb acc{0, 0, 0};
            float wsum = 0;
            for (const Tap& t : taps) {
                int qx = lx + t.dx, qy = ly + t.dy;
                if (qx < 0 || qy < 0 || qx >= lw || qy >= lh) continue;
                const size_t qi = static_cast<size_t>(qy) * lw + qx;
                const float rq = std::max(std::fabs(lowC[qi]), 0.5f);
                float cover = std::clamp(rq + 0.5f - t.dist, 0.0f, 1.0f);
                if (cover <= 0) continue;
                if (lowN[qi] > 0 && np > 0 && lowN[qi] < farther)
                    cover *= std::clamp(std::max(cp, 0.5f) + 0.5f - t.dist, 0.0f, 1.0f);
                if (cover <= 0) continue;
                const float w = cover / (rq * rq);
                acc.r += w * low[qi].r, acc.g += w * low[qi].g, acc.b += w * low[qi].b;
                wsum += w;
            }
            blurred[pi] = wsum > 0 ? Rgb{acc.r / wsum, acc.g / wsum, acc.b / wsum} : low[pi];
        }
    });

    // 3. Blend at full size. The reduced layer is upsampled with weights that also fall with the
    // circle difference (a joint bilateral upsampling), so a blurred background next to a sharp
    // subject does not take the subject's colour from the shared reduced blocks.
    parallelRows(H / 2, p.threads, [&](int row) {
        // The two rows of one chroma row; the output chroma is the mean of the four pixels' new
        // chroma.
        const int y0 = row * 2;
        const uint8_t* cr = in.uv + static_cast<size_t>(row) * in.uvStride;
        std::vector<uint8_t> yOut(static_cast<size_t>(W) * 2);
        std::vector<float> uA(W / 2, 0.0f), vA(W / 2, 0.0f);
        for (int dy = 0; dy < 2; ++dy) {
            const int y = y0 + dy;
            const uint8_t* yr = in.y + static_cast<size_t>(y) * in.yStride;
            const float fy = (y + 0.5f) / s - 0.5f;
            const int ly0 = static_cast<int>(std::floor(fy));
            const float ay = fy - ly0;
            for (int x = 0; x < W; ++x) {
                const uint8_t* c = cr + (x & ~1);
                Rgb v = yuvToRgb(yr[x], c[iu], c[iv]);
                Rgb lin{g.lin[toByte(v.r)], g.lin[toByte(v.g)], g.lin[toByte(v.b)]};
                const float n = depthAt(depth, (x + 0.5f) / W, (y + 0.5f) / H);
                const float cfull = circle(n);
                const float alpha = std::clamp((std::fabs(cfull) - 0.5f) / s, 0.0f, 1.0f);
                Rgb o = lin;
                if (alpha > 0) {
                    const float fx = (x + 0.5f) / s - 0.5f;
                    const int lx0 = static_cast<int>(std::floor(fx));
                    const float ax = fx - lx0;
                    Rgb b{0, 0, 0};
                    float wsum = 0;
                    for (int j = 0; j < 2; ++j)
                        for (int i = 0; i < 2; ++i) {
                            int lx = std::clamp(lx0 + i, 0, lw - 1), ly = std::clamp(ly0 + j, 0, lh - 1);
                            const size_t li = static_cast<size_t>(ly) * lw + lx;
                            float dc = lowC[li] - cfull / s;
                            float w = ((i ? ax : 1 - ax) * (j ? ay : 1 - ay) + 1e-3f) / (1 + dc * dc);
                            b.r += w * blurred[li].r, b.g += w * blurred[li].g, b.b += w * blurred[li].b;
                            wsum += w;
                        }
                    b.r /= wsum, b.g /= wsum, b.b /= wsum;
                    o = {lin.r + alpha * (b.r - lin.r), lin.g + alpha * (b.g - lin.g), lin.b + alpha * (b.b - lin.b)};
                }
                const float R8 = encode(o.r), G8 = encode(o.g), B8 = encode(o.b);
                yOut[static_cast<size_t>(dy) * W + x] = toByte(0.299f * R8 + 0.587f * G8 + 0.114f * B8);
                uA[x / 2] += -0.168736f * R8 - 0.331264f * G8 + 0.5f * B8;
                vA[x / 2] += 0.5f * R8 - 0.418688f * G8 - 0.081312f * B8;
            }
        }
        // Written after both rows were read: the output may be the input.
        for (int dy = 0; dy < 2; ++dy)
            std::copy_n(yOut.data() + static_cast<size_t>(dy) * W, W, out.y + static_cast<size_t>(y0 + dy) * out.yStride);
        uint8_t* co = out.uv + static_cast<size_t>(row) * out.uvStride;
        for (int x = 0; x < W; x += 2) {
            co[x + ou] = toByte(uA[x / 2] / 4 + 128);
            co[x + ov] = toByte(vA[x / 2] / 4 + 128);
        }
    });
    if (stats) stats->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

}  // namespace hyos::bokeh
