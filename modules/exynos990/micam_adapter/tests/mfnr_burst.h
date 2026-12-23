// HyOS990: a synthetic YUV 4:2:0 burst for the MFNR comparison tests (tests/mfnr_cl_test.cpp on the PC,
// tests/mfnr_tool.cpp on the device): a textured scene seen through known offsets, with noise, one
// blurred frame, an object present in one frame only, and row pitches larger than the width.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include "../plugins/hwproc/mfnr.h"

namespace hyos::mfnrtest {

// A frame that owns its planes (luma pitch width + pad, chroma pitch the same).
struct Frame {
    std::vector<uint8_t> y, uv;
    hyos::mfnr::Image im;
    Frame(int w, int h, int pad) : y(static_cast<size_t>(w + pad) * h), uv(static_cast<size_t>(w + pad) * (h / 2)) {
        im.y = y.data();
        im.uv = uv.data();
        im.width = w;
        im.height = h;
        im.stride = w + pad;
        im.uvStride = w + pad;
    }
};

// `count` frames of w x h (w and h even, at least 256), deterministic for a seed.
inline std::vector<Frame> burst(int w, int h, int count, unsigned seed) {
    const int m = 48, cw = w + 2 * m, ch = h + 2 * m;
    std::vector<uint8_t> canvas(static_cast<size_t>(cw) * ch), cu(canvas.size()), cv(canvas.size());
    for (int y = 0; y < ch; ++y)
        for (int x = 0; x < cw; ++x) {
            double v = 90 + 50 * std::sin(x * 0.07) * std::cos(y * 0.05) + 0.05 * x;
            if (((x / 37) + (y / 29)) % 2) v += 40;
            canvas[static_cast<size_t>(y) * cw + x] = static_cast<uint8_t>(std::clamp(v, 0.0, 255.0));
            cu[static_cast<size_t>(y) * cw + x] = static_cast<uint8_t>(128 + 30 * std::sin(x * 0.01));
            cv[static_cast<size_t>(y) * cw + x] = static_cast<uint8_t>(128 + 30 * std::cos(y * 0.013));
        }
    static const int offs[8][2] = {{0, 0}, {5, -3}, {-7, 4}, {12, 9}, {-2, -11}, {3, 6}, {-9, -5}, {8, 2}};
    std::mt19937 rng(seed);
    std::normal_distribution<double> noise(0, 8);
    std::vector<Frame> frames;
    frames.reserve(count);
    for (int i = 0; i < count; ++i) {
        frames.emplace_back(w, h, 32 + 16 * (i % 2));
        hyos::mfnr::Image& f = frames.back().im;
        const int ox = offs[i % 8][0], oy = offs[i % 8][1];
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const int cx = x + m + ox, cy = y + m + oy;
                double v = canvas[static_cast<size_t>(cy) * cw + cx];
                if (i == 2) {  // blurred frame
                    double s = 0;
                    for (int k = -2; k <= 2; ++k)
                        for (int j = -2; j <= 2; ++j) s += canvas[static_cast<size_t>(cy + k) * cw + cx + j];
                    v = s / 25;
                }
                if (i == 1 && x >= w / 3 && x < w / 3 + 120 && y >= h / 3 && y < h / 3 + 120) v = 250;  // object
                f.y[static_cast<size_t>(y) * f.stride + x] = static_cast<uint8_t>(std::clamp(v + noise(rng), 0.0, 255.0));
            }
        for (int y = 0; y < h / 2; ++y)
            for (int x = 0; x < w / 2; ++x) {
                const int cx = 2 * x + m + ox, cy = 2 * y + m + oy;
                f.uv[static_cast<size_t>(y) * f.uvStride + 2 * x] =
                    static_cast<uint8_t>(std::clamp(cv[static_cast<size_t>(cy) * cw + cx] + noise(rng) / 2, 0.0, 255.0));
                f.uv[static_cast<size_t>(y) * f.uvStride + 2 * x + 1] =
                    static_cast<uint8_t>(std::clamp(cu[static_cast<size_t>(cy) * cw + cx] + noise(rng) / 2, 0.0, 255.0));
            }
    }
    return frames;
}

// Bytes of the w x h picture (luma and chroma) that differ between two images.
inline uint64_t differences(const hyos::mfnr::Image& a, const hyos::mfnr::Image& b) {
    uint64_t bad = 0;
    for (int y = 0; y < a.height; ++y)
        for (int x = 0; x < a.width; ++x) bad += a.y[static_cast<size_t>(y) * a.stride + x] != b.y[static_cast<size_t>(y) * b.stride + x];
    for (int y = 0; y < a.height / 2; ++y)
        for (int x = 0; x < a.width; ++x)
            bad += a.uv[static_cast<size_t>(y) * a.uvStride + x] != b.uv[static_cast<size_t>(y) * b.uvStride + x];
    return bad;
}

}  // namespace hyos::mfnrtest
