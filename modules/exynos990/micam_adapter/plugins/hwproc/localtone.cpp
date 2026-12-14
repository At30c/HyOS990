// HyOS990: local tone mapping of the RAW development (raw2yuv.h, localToneMap).
// Smoothing: the guided filter of K. He, J. Sun and X. Tang, "Guided Image Filtering" (ECCV 2010),
// self-guided on the log luminance, as an edge-preserving base layer (the base/detail split of
// F. Durand and J. Dorsey, "Fast Bilateral Filtering for the Display of High-Dynamic-Range
// Images", SIGGRAPH 2002, with the guided filter in place of the bilateral one).
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <cmath>

#include "raw2yuv.h"

namespace hyos::raw2yuv {
namespace {

constexpr int kRadius = 4;      // guided filter radius, in grid points
constexpr float kEps = 0.3f;    // guided filter regulariser, in stops squared
constexpr float kFloor = 1.0f / 4096;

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

float percentile(std::vector<float> v, double q) {
    const size_t k = std::min(v.size() - 1, static_cast<size_t>(q * (v.size() - 1) + 0.5));
    std::nth_element(v.begin(), v.begin() + static_cast<ptrdiff_t>(k), v.end());
    return v[k];
}

}  // namespace

float gainAt(const Params& p, int width, int height, float x, float y) {
    if (p.gainWidth < 2 || p.gainHeight < 2 || p.gain.size() != static_cast<size_t>(p.gainWidth) * p.gainHeight)
        return 1.0f;
    const float gx = std::clamp(x * (p.gainWidth - 1) / (width - 1), 0.0f, static_cast<float>(p.gainWidth - 1));
    const float gy = std::clamp(y * (p.gainHeight - 1) / (height - 1), 0.0f, static_cast<float>(p.gainHeight - 1));
    const int ix = std::min(static_cast<int>(gx), p.gainWidth - 2);
    const int iy = std::min(static_cast<int>(gy), p.gainHeight - 2);
    const float fx = gx - ix, fy = gy - iy;
    const float* m = p.gain.data();
    const int w = p.gainWidth;
    const float top = m[iy * w + ix] * (1 - fx) + m[iy * w + ix + 1] * fx;
    const float bottom = m[(iy + 1) * w + ix] * (1 - fx) + m[(iy + 1) * w + ix + 1] * fx;
    return top * (1 - fy) + bottom * fy;
}

bool localToneMap(const RawImage& raw, Params* params, const LocalTone& options, LocalToneStats* stats) {
    Params& p = *params;
    p.gain.clear();
    p.gainWidth = p.gainHeight = 0;
    const int w = raw.width & ~1, h = raw.height & ~1;
    const int cell = std::max(4, options.cell & ~1);
    if (raw.data == nullptr || w < 4 * cell || h < 4 * cell) return false;
    const int gw = (w - 1) / cell + 2, gh = (h - 1) / cell + 2;
    std::vector<float> lum(static_cast<size_t>(gw) * gh), logLum(lum.size());

    // 1. Linear luminance (R + 2G + B) / 4 after black, white and white balance, every second
    // quad of a cell-wide box around each grid point.
    for (int j = 0; j < gh; ++j)
        for (int i = 0; i < gw; ++i) {
            const int cx = static_cast<int>(static_cast<double>(i) * (w - 1) / (gw - 1));
            const int cy = static_cast<int>(static_cast<double>(j) * (h - 1) / (gh - 1));
            const int x0 = std::max(0, (cx - cell / 2) & ~1), x1 = std::min(w, cx + cell / 2);
            const int y0 = std::max(0, (cy - cell / 2) & ~1), y1 = std::min(h, cy + cell / 2);
            double sum = 0;
            int n = 0;
            for (int y = y0; y + 1 < y1; y += 4)
                for (int x = x0; x + 1 < x1; x += 4) {
                    float rgb[4] = {0, 0, 0, 0};  // R, Geven, Godd, B
                    for (int k = 0; k < 4; ++k) {
                        const int sx = x + (k & 1), sy = y + (k >> 1);
                        const int c = channelOf(p.cfa, sx, sy);
                        const float range = std::max(1.0f, p.white - p.black[c]);
                        const float v = (raw.data[static_cast<size_t>(sy) * raw.stride + sx] - p.black[c]) / range;
                        rgb[c] = std::clamp(v * p.gains[c], 0.0f, 1.0f);
                    }
                    sum += (rgb[0] + rgb[1] + rgb[2] + rgb[3]) / 4;
                    ++n;
                }
            const float l = n ? static_cast<float>(sum / n) : 0.0f;
            lum[static_cast<size_t>(j) * gw + i] = l;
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
    std::vector<float> base(logLum.size());
    for (size_t k = 0; k < base.size(); ++k) base[k] = ma[k] * logLum[k] + mb[k];

    // 3. Gain: compress the distance below (bright end - keepStops).
    const float bright = percentile(base, 0.99), dark = percentile(base, 0.01);
    const float knee = bright - options.keepStops;
    p.gain.resize(base.size());
    double before = 0, after = 0, maxGain = 1;
    for (size_t k = 0; k < base.size(); ++k) {
        const float below = std::max(0.0f, knee - base[k]);
        const float stops = std::clamp(options.compression * below, 0.0f, options.maxStops);
        p.gain[k] = std::exp2(stops);
        before += lum[k];
        after += std::min(1.0f, lum[k] * p.gain[k]);
        maxGain = std::max(maxGain, static_cast<double>(p.gain[k]));
    }
    p.gainWidth = gw;
    p.gainHeight = gh;
    if (stats != nullptr) {
        stats->meanBefore = before / base.size();
        stats->meanAfter = after / base.size();
        stats->rangeStops = bright - dark;
        stats->maxGain = maxGain;
    }
    return true;
}

}  // namespace hyos::raw2yuv
