// HyOS990: CPU reference of the RAW to YUV development (raw2yuv.h). The OpenCL kernels in
// raw2yuv_cl.cpp run the same math, step for step; keep both in step.
// Demosaic: H. S. Malvar, L. He and R. Cutler, "High-quality linear interpolation for demosaicing
// of Bayer-patterned color images", ICASSP 2004 (the published 5x5 filters).
// By At30c, GPL-3.0-or-later.
#include "raw2yuv.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace hyos::raw2yuv {

std::vector<float> srgbCurve(int points) {
    std::vector<float> curve(std::max(points, 2));
    for (size_t i = 0; i < curve.size(); ++i) {
        const double v = static_cast<double>(i) / (curve.size() - 1);
        curve[i] = static_cast<float>(v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055);
    }
    return curve;
}

namespace {

// Mirror at the edges without repeating the edge sample: the colour filter parity is kept.
inline int mirror(int v, int size) {
    if (v < 0) return -v;
    if (v >= size) return 2 * (size - 1) - v;
    return v;
}

float shading(const Params& p, int width, int height, int x, int y, int c) {
    if (p.lscWidth < 2 || p.lscHeight < 2) return 1.0f;
    const float gx = static_cast<float>(x) * (p.lscWidth - 1) / (width - 1);
    const float gy = static_cast<float>(y) * (p.lscHeight - 1) / (height - 1);
    const int ix = std::min(static_cast<int>(gx), p.lscWidth - 2);
    const int iy = std::min(static_cast<int>(gy), p.lscHeight - 2);
    const float fx = gx - ix, fy = gy - iy;
    const float* m = p.lsc.data();
    const int w = p.lscWidth;
    const float top = m[(iy * w + ix) * 4 + c] * (1 - fx) + m[(iy * w + ix + 1) * 4 + c] * fx;
    const float bottom = m[((iy + 1) * w + ix) * 4 + c] * (1 - fx) + m[((iy + 1) * w + ix + 1) * 4 + c] * fx;
    return top * (1 - fy) + bottom * fy;
}

inline float toneOf(const std::vector<float>& tone, float v) {
    const float t = std::clamp(v, 0.0f, 1.0f) * (tone.size() - 1);
    const int i = std::min(static_cast<int>(t), static_cast<int>(tone.size()) - 2);
    const float f = t - i;
    return tone[i] * (1 - f) + tone[i + 1] * f;
}

inline uint8_t byteOf(float v) {
    return static_cast<uint8_t>(std::clamp(static_cast<int>(v + 0.5f), 0, 255));
}

class Cpu final : public Raw2Yuv {
public:
    explicit Cpu(int threads) : threads_(std::max(threads, 1)) {}
    const char* name() const override { return "cpu"; }

    bool develop(const RawImage& raw, const Params& p, const YuvImage& out) override {
        const int w = raw.width, h = raw.height;
        if (raw.data == nullptr || w < 4 || h < 4 || (w & 1) || (h & 1) || out.width != w || out.height != h ||
            out.y == nullptr || out.uv == nullptr ||
            (!p.lsc.empty() && p.lsc.size() != static_cast<size_t>(p.lscWidth) * p.lscHeight * 4) ||
            (!p.gain.empty() && p.gain.size() != static_cast<size_t>(p.gainWidth) * p.gainHeight)) {
            return false;
        }
        const std::vector<float> tone = p.tone.size() >= 2 ? p.tone : srgbCurve(4096);
        balanced_.resize(static_cast<size_t>(w) * h);
        // 1. Black and white level, lens shading, white balance; clipped at 1 so a saturated
        // highlight stays neutral.
        parallel(h, [&](int y0, int y1) {
            for (int y = y0; y < y1; ++y) {
                for (int x = 0; x < w; ++x) {
                    const int c = channelOf(p.cfa, x, y);
                    const float range = p.white - p.black[c];
                    float v = (raw.data[static_cast<size_t>(y) * raw.stride + x] - p.black[c]) / range;
                    v *= shading(p, w, h, x, y, c) * p.gains[c];
                    balanced_[static_cast<size_t>(y) * w + x] = std::clamp(v, 0.0f, 1.0f);
                }
            }
        });
        // 2. Per 2x2 block: demosaic, colour matrix, tone, YUV with the block's mean chroma.
        parallel(h / 2, [&](int b0, int b1) {
            for (int by = b0; by < b1; ++by) {
                for (int bx = 0; bx < w / 2; ++bx) {
                    const float g = gainAt(p, w, h, bx * 2 + 0.5f, by * 2 + 0.5f);
                    float cb = 0, cr = 0;
                    for (int k = 0; k < 4; ++k) {
                        const int x = bx * 2 + (k & 1), y = by * 2 + (k >> 1);
                        float rgb[3];
                        demosaic(p.cfa, w, h, x, y, rgb);
                        float o[3];
                        for (int i = 0; i < 3; ++i) {
                            const float v = p.ccm[i * 3] * rgb[0] + p.ccm[i * 3 + 1] * rgb[1] + p.ccm[i * 3 + 2] * rgb[2];
                            o[i] = toneOf(tone, v * g);
                        }
                        out.y[static_cast<size_t>(y) * out.yStride + x] =
                                byteOf(255.0f * (0.299f * o[0] + 0.587f * o[1] + 0.114f * o[2]));
                        cb += -0.168736f * o[0] - 0.331264f * o[1] + 0.5f * o[2];
                        cr += 0.5f * o[0] - 0.418688f * o[1] - 0.081312f * o[2];
                    }
                    uint8_t* uv = out.uv + static_cast<size_t>(by) * out.uvStride + bx * 2;
                    const uint8_t u = byteOf(128.0f + 255.0f * cb / 4), v = byteOf(128.0f + 255.0f * cr / 4);
                    uv[0] = out.vu ? v : u;
                    uv[1] = out.vu ? u : v;
                }
            }
        });
        return true;
    }

private:
    template <typename F>
    void parallel(int rows, F&& body) {
        std::vector<std::thread> pool;
        const int n = std::min(threads_, rows);
        for (int t = 0; t < n; ++t) {
            pool.emplace_back([&, t] { body(rows * t / n, rows * (t + 1) / n); });
        }
        for (auto& thread : pool) thread.join();
    }

    void demosaic(int cfa, int w, int h, int x, int y, float rgb[3]) const {
        auto P = [&](int dx, int dy) {
            return balanced_[static_cast<size_t>(mirror(y + dy, h)) * w + mirror(x + dx, w)];
        };
        const int c = channelOf(cfa, x, y);
        const float c0 = P(0, 0);
        if (c == 1 || c == 2) {  // green: one colour on the row, the other on the column
            const float diagonal = P(-1, -1) + P(1, -1) + P(-1, 1) + P(1, 1);
            const float row = (5 * c0 - diagonal - P(-2, 0) - P(2, 0) + 0.5f * (P(0, -2) + P(0, 2)) +
                               4 * (P(-1, 0) + P(1, 0))) / 8;
            const float column = (5 * c0 - diagonal - P(0, -2) - P(0, 2) + 0.5f * (P(-2, 0) + P(2, 0)) +
                                  4 * (P(0, -1) + P(0, 1))) / 8;
            const bool redOnRow = channelOf(cfa, x + 1, y) == 0;
            rgb[0] = redOnRow ? row : column;
            rgb[1] = c0;
            rgb[2] = redOnRow ? column : row;
        } else {  // red or blue
            const float cross = P(-1, 0) + P(1, 0) + P(0, -1) + P(0, 1);
            const float far = P(-2, 0) + P(2, 0) + P(0, -2) + P(0, 2);
            const float diagonal = P(-1, -1) + P(1, -1) + P(-1, 1) + P(1, 1);
            const float green = (4 * c0 + 2 * cross - far) / 8;
            const float other = (6 * c0 + 2 * diagonal - 1.5f * far) / 8;
            rgb[0] = c == 0 ? c0 : other;
            rgb[1] = green;
            rgb[2] = c == 0 ? other : c0;
        }
        for (int i = 0; i < 3; ++i) rgb[i] = std::max(rgb[i], 0.0f);
    }

    int threads_;
    std::vector<float> balanced_;
};

}  // namespace

std::unique_ptr<Raw2Yuv> createCpu(int threads) {
    return std::make_unique<Cpu>(threads);
}

}  // namespace hyos::raw2yuv
