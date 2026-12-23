// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: the tone of the YUV HDR photo (see yuvtone.h). By At30c, GPL-3.0-or-later.
//
// 1. Linear luminance at the points of a grid (cells of `cell` pixels): the mean of the luma read
//    through the inverse sRGB curve, every 4th pixel of a cell-wide box around each point.
// 2. Base layer: the self-guided filter of the log luminance (as localtone.cpp).
// 3. Gain per point: shoulder(base, gain) / base, between 1 and gain: the dark regions get the whole
//    gain, the bright ones less, the brightest about none.
// 4. Each pixel: its linear luminance times the gain of its place (bilinear between the points),
//    clipped at 1, back through the sRGB curve; each chroma sample scaled by the ratio of its 2x2
//    block's new luma to the old one (the YUV of the ISP is gamma encoded: a pixel whose linear RGB
//    all scale by k keeps its hue with Y, U - 128 and V - 128 all scaled by about the same factor).
#include "yuvtone.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

namespace hyos::yuvtone {
namespace {

constexpr int kRadius = 4;     // guided filter radius, in grid points
constexpr float kEps = 0.3f;   // guided filter regulariser, in stops squared
constexpr float kFloor = 1.0f / 4096;
constexpr int kGammaSteps = 4096;

float toLinear(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float toGamma(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f; }

// Box mean of radius r over a w x h grid (edges: the window is clipped), through an integral image.
std::vector<float> boxMean(const std::vector<float>& in, int w, int h, int r) {
    std::vector<double> sum(static_cast<size_t>(w + 1) * (h + 1), 0.0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            sum[static_cast<size_t>(y + 1) * (w + 1) + x + 1] = in[static_cast<size_t>(y) * w + x] +
                                                                 sum[static_cast<size_t>(y) * (w + 1) + x + 1] +
                                                                 sum[static_cast<size_t>(y + 1) * (w + 1) + x] -
                                                                 sum[static_cast<size_t>(y) * (w + 1) + x];
    std::vector<float> out(in.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int x0 = std::max(0, x - r), x1 = std::min(w, x + r + 1);
            const int y0 = std::max(0, y - r), y1 = std::min(h, y + r + 1);
            const double s = sum[static_cast<size_t>(y1) * (w + 1) + x1] - sum[static_cast<size_t>(y0) * (w + 1) + x1] -
                             sum[static_cast<size_t>(y1) * (w + 1) + x0] + sum[static_cast<size_t>(y0) * (w + 1) + x0];
            out[static_cast<size_t>(y) * w + x] = static_cast<float>(s / ((x1 - x0) * (y1 - y0)));
        }
    return out;
}

}  // namespace

float shoulder(float v, float gain) { return v * gain / (1.0f + (gain - 1.0f) * v); }

bool apply(const Frame& f, const Options& o, Stats* stats, int threads) {
    const auto start = std::chrono::steady_clock::now();
    if (f.y == nullptr || f.uv == nullptr || !(o.gain > 1.0f)) return false;
    const int w = f.width & ~1, h = f.height & ~1;
    const int cell = std::max(4, o.cell & ~1);
    if (w < 4 * cell || h < 4 * cell) return false;
    threads = std::clamp(threads, 1, 8);

    float lin[256];
    for (int v = 0; v < 256; ++v) lin[v] = toLinear(v / 255.0f);
    static const std::vector<uint8_t> gam = [] {
        std::vector<uint8_t> t(kGammaSteps);
        for (int i = 0; i < kGammaSteps; ++i)
            t[i] = static_cast<uint8_t>(std::lround(std::clamp(toGamma(static_cast<float>(i) / (kGammaSteps - 1)), 0.0f, 1.0f) * 255));
        return t;
    }();

    // 1. Grid luminance.
    const int gw = (w - 1) / cell + 2, gh = (h - 1) / cell + 2;
    std::vector<float> logLum(static_cast<size_t>(gw) * gh);
    double before = 0;
    for (int j = 0; j < gh; ++j)
        for (int i = 0; i < gw; ++i) {
            const int cx = static_cast<int>(static_cast<double>(i) * (w - 1) / (gw - 1));
            const int cy = static_cast<int>(static_cast<double>(j) * (h - 1) / (gh - 1));
            const int x0 = std::max(0, cx - cell / 2), x1 = std::min(w, cx + cell / 2);
            const int y0 = std::max(0, cy - cell / 2), y1 = std::min(h, cy + cell / 2);
            double sum = 0, raw = 0;
            int n = 0;
            for (int y = y0; y < y1; y += 4) {
                const uint8_t* row = f.y + static_cast<size_t>(y) * f.stride;
                for (int x = x0; x < x1; x += 4) {
                    sum += lin[row[x]];
                    raw += row[x];
                    ++n;
                }
            }
            const float l = n ? static_cast<float>(sum / n) : 0.0f;
            before += n ? raw / n : 0;
            logLum[static_cast<size_t>(j) * gw + i] = std::log2(std::max(l, kFloor));
        }

    // 2. Base layer: self-guided filter of the log luminance.
    std::vector<float> sq(logLum.size());
    for (size_t k = 0; k < sq.size(); ++k) sq[k] = logLum[k] * logLum[k];
    const std::vector<float> mean = boxMean(logLum, gw, gh, kRadius), meanSq = boxMean(sq, gw, gh, kRadius);
    std::vector<float> a(logLum.size()), b(logLum.size());
    for (size_t k = 0; k < a.size(); ++k) {
        const float var = std::max(0.0f, meanSq[k] - mean[k] * mean[k]);
        a[k] = var / (var + kEps);
        b[k] = mean[k] - a[k] * mean[k];
    }
    const std::vector<float> ma = boxMean(a, gw, gh, kRadius), mb = boxMean(b, gw, gh, kRadius);

    // 3. Gain per grid point.
    std::vector<float> gain(logLum.size());
    double maxGain = 1, minGain = o.gain;
    for (size_t k = 0; k < gain.size(); ++k) {
        const float base = std::clamp(std::exp2(ma[k] * logLum[k] + mb[k]), kFloor, 1.0f);
        gain[k] = std::clamp(shoulder(base, o.gain) / base, 1.0f, o.gain);
        maxGain = std::max(maxGain, static_cast<double>(gain[k]));
        minGain = std::min(minGain, static_cast<double>(gain[k]));
    }

    // 4. The pixels, two rows (one chroma row) at a time.
    auto gainAt = [&](float gx, float gy) {
        const int ix = std::min(static_cast<int>(gx), gw - 2), iy = std::min(static_cast<int>(gy), gh - 2);
        const float fx = gx - ix, fy = gy - iy;
        const float* m = gain.data();
        const float top = m[iy * gw + ix] * (1 - fx) + m[iy * gw + ix + 1] * fx;
        const float bottom = m[(iy + 1) * gw + ix] * (1 - fx) + m[(iy + 1) * gw + ix + 1] * fx;
        return top * (1 - fy) + bottom * fy;
    };
    std::vector<double> after(threads, 0.0);
    auto work = [&](int t) {
        std::vector<float> gxs(w);
        for (int x = 0; x < w; ++x) gxs[x] = std::clamp(static_cast<float>(x) * (gw - 1) / (w - 1), 0.0f, gw - 1.0f);
        double sum = 0;
        for (int y = 2 * t; y < h; y += 2 * threads) {
            uint8_t* r0 = f.y + static_cast<size_t>(y) * f.stride;
            uint8_t* r1 = r0 + f.stride;
            uint8_t* c = f.uv + static_cast<size_t>(y / 2) * f.uvStride;
            const float gy0 = std::clamp(static_cast<float>(y) * (gh - 1) / (h - 1), 0.0f, gh - 1.0f);
            const float gy1 = std::clamp(static_cast<float>(y + 1) * (gh - 1) / (h - 1), 0.0f, gh - 1.0f);
            for (int x = 0; x < w; x += 2) {
                int oldSum = 0, newSum = 0;
                for (int k = 0; k < 4; ++k) {
                    uint8_t* p = (k < 2 ? r0 : r1) + x + (k & 1);
                    const float g = gainAt(gxs[x + (k & 1)], k < 2 ? gy0 : gy1);
                    const float l = std::min(1.0f, lin[*p] * g);
                    const uint8_t v = gam[static_cast<int>(l * (kGammaSteps - 1) + 0.5f)];
                    oldSum += *p;
                    newSum += v;
                    *p = v;
                }
                sum += newSum;
                const float ratio = std::min(4.0f, (newSum + 2.0f) / (oldSum + 2.0f));
                for (int k = 0; k < 2; ++k) {
                    const float v = 128.0f + (c[x + k] - 128.0f) * ratio;
                    c[x + k] = static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L));
                }
            }
        }
        after[t] = sum;
    };
    std::vector<std::thread> pool;
    for (int t = 1; t < threads; ++t) pool.emplace_back(work, t);
    work(0);
    for (auto& th : pool) th.join();

    if (stats != nullptr) {
        double total = 0;
        for (double s : after) total += s;
        stats->meanBefore = before / (static_cast<double>(gw) * gh);
        stats->meanAfter = total / (static_cast<double>(w) * h);
        stats->maxGain = maxGain;
        stats->minGain = minGain;
        stats->milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    return true;
}

}  // namespace hyos::yuvtone
