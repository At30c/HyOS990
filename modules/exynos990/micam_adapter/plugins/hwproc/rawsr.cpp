// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame RAW16 super resolution (see rawsr.h). By At30c, GPL-3.0-or-later.
//
// Coordinates: a sample (x, y) covers the pixel square [x, x+1) x [y, y+1), its centre at
// (x + 0.5, y + 0.5). Two guides, both on a square-root scale (the shot noise is then about the
// same at every level, so one noise figure serves the whole frame; 0..255 against the
// reference's 99.5th percentile):
// - the quad guide, one value per 2x2 Bayer quad (sum above black), for the coarse search: all the
//   quad guides cover the same region (the crop and a margin), so an offset between two of them is
//   the motion between the frames, in quads;
// - the sliding guide, the sum of the 2x2 samples whose top left is (x, y), one per pixel: every
//   2x2 window holds one red, one blue and two greens whatever its phase, so it is the same
//   filtered scene at every position and follows a sub-pixel shift, unlike the quad guide, whose
//   colour mix changes with a one-pixel shift. The fine search, Lucas-Kanade and the robustness
//   test use it. Its value at (x, y) is centred on (x + 1, y + 1).
#include "rawsr.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <thread>

namespace hyos::rawsr {
namespace {

constexpr int kTile = 32;         // alignment tile side, pixels
constexpr int kMargin = 48;       // quad guide margin around the crop, quads (96 pixels)
constexpr int kSearch8 = 5;       // global search on the 1/8 quad guide (+-40 quads)
constexpr int kRefine2 = 3;       // global refinement on the 1/2 quad guide (4-pixel steps)
constexpr int kGlobalPatch = 256; // global fine alignment: a central patch of the crop, pixels
constexpr int kGlobalSearchPx = 3;  // its search on the sliding guide around the coarse offset
constexpr int kTileSearchPx = 3;  // tile search on the sliding guide around the global offset, pixels
constexpr int kPad = kTileSearchPx + 4;  // sliding guide patch border: the search and Lucas-Kanade
constexpr float kMaxSubpixel = 1.5f;     // largest Lucas-Kanade move off the block match, pixels
// Kernel sigma in pixels for one frame: the green sites are 1.4 pixels apart, red and blue 2. More
// frames put more samples near every output pixel, so the kernel narrows with the local frame
// count (the robustness weights summed): kNarrow[bucket] for 1, 2, 3-4 and 5 or more frames. Only
// frames at other sub-pixel positions add samples, though (a burst from a tripod repeats the same
// ones, and a narrow kernel then only makes the interpolation blocky): the bucket is capped by the
// number of distinct phases of the frames' shifts, 0.5-pixel cells of the 2-pixel Bayer period
// (1, 2, 3-4, 5 or more cells).
constexpr float kSigma[3] = {0.8f, 0.55f, 0.8f};
constexpr float kNarrow[4] = {1.0f, 0.9f, 0.8f, 0.7f};
inline int bucketOf(float count) {
    return count < 1.5f ? 0 : count < 2.5f ? 1 : count < 4.5f ? 2 : 3;
}
constexpr int kLutSize = 1024;  // Gaussian of the squared distance, 0..kLutMax
constexpr float kLutMax = 9.0f;

// The colour of a CFA position: 0 red, 1 green, 2 blue; and its index into [R, Geven, Godd, B].
inline int colourOf(int cfa, int x, int y) {
    static const int8_t k[4][4] = {{0, 1, 1, 2}, {1, 0, 2, 1}, {1, 2, 0, 1}, {2, 1, 1, 0}};
    return k[cfa & 3][((y & 1) << 1) | (x & 1)];
}
inline int channelOf(int cfa, int x, int y) {
    static const int8_t k[4][4] = {{0, 1, 2, 3}, {1, 0, 3, 2}, {1, 3, 0, 2}, {3, 1, 2, 0}};
    return k[cfa & 3][((y & 1) << 1) | (x & 1)];
}

struct Plane {
    std::vector<float> px;
    int w = 0, h = 0;
    void resize(int width, int height) {
        w = width;
        h = height;
        px.assign(static_cast<size_t>(w) * h, 0.0f);
    }
    float at(int x, int y) const { return px[static_cast<size_t>(y) * w + x]; }
    const float* row(int y) const { return px.data() + static_cast<size_t>(y) * w; }
    float* row(int y) { return px.data() + static_cast<size_t>(y) * w; }
};

// Bilinear sample, clamped to the plane.
inline float sample(const Plane& p, float x, float y) {
    x = std::clamp(x, 0.0f, p.w - 1.001f);
    y = std::clamp(y, 0.0f, p.h - 1.001f);
    const int ix = static_cast<int>(x), iy = static_cast<int>(y);
    const float fx = x - ix, fy = y - iy;
    const float* a = p.row(iy) + ix;
    const float* b = a + p.w;
    return (a[0] * (1 - fx) + a[1] * fx) * (1 - fy) + (b[0] * (1 - fx) + b[1] * fx) * fy;
}

Plane down2(const Plane& in) {
    Plane p;
    p.resize(in.w / 2, in.h / 2);
    for (int y = 0; y < p.h; ++y) {
        const float* a = in.row(2 * y);
        const float* b = in.row(2 * y + 1);
        float* o = p.row(y);
        for (int x = 0; x < p.w; ++x) o[x] = 0.25f * (a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1]);
    }
    return p;
}

// The guide region, in quads.
struct Region {
    int x = 0, y = 0, w = 0, h = 0;
};

// The guides of one frame: the square-root of a 2x2 sum above black, times `scale`.
struct Guide {
    const Raw* f = nullptr;
    int black = 0;
    float scale = 1;
    int W = 0, H = 0;
    // Sliding: top left (x, y), clamped so the window stays in the frame.
    float slide(int x, int y) const {
        x = std::clamp(x, 0, W - 2);
        y = std::clamp(y, 0, H - 2);
        const uint16_t* a = f->data + static_cast<size_t>(y) * f->stride + x;
        const uint16_t* b = a + f->stride;
        return scale * std::sqrt(static_cast<float>(std::max(0, a[0] + a[1] + b[0] + b[1] - 4 * black)));
    }
    // Sliding guide at a fractional top left, bilinear.
    float slideAt(float x, float y) const {
        const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y));
        const float fx = x - ix, fy = y - iy;
        return (slide(ix, iy) * (1 - fx) + slide(ix + 1, iy) * fx) * (1 - fy) +
               (slide(ix, iy + 1) * (1 - fx) + slide(ix + 1, iy + 1) * fx) * fy;
    }
    // A w x h patch of the sliding guide from top left (x0, y0).
    Plane patch(int x0, int y0, int w, int h) const {
        Plane p;
        p.resize(w, h);
        for (int y = 0; y < h; ++y) {
            float* o = p.row(y);
            for (int x = 0; x < w; ++x) o[x] = slide(x0 + x, y0 + y);
        }
        return p;
    }
    // The quad guide over a region (quad (qx, qy) = sliding (2qx, 2qy)).
    Plane quads(const Region& r) const {
        Plane p;
        p.resize(r.w, r.h);
        for (int y = 0; y < r.h; ++y) {
            float* o = p.row(y);
            for (int x = 0; x < r.w; ++x) o[x] = slide(2 * (r.x + x), 2 * (r.y + y));
        }
        return p;
    }
};

double laplacianEnergy(const Plane& p) {
    double sum = 0;
    long n = 0;
    for (int y = 1; y + 1 < p.h; ++y) {
        const float* u = p.row(y - 1);
        const float* c = p.row(y);
        const float* d = p.row(y + 1);
        for (int x = 1; x + 1 < p.w; ++x) {
            sum += std::abs(4 * c[x] - c[x - 1] - c[x + 1] - u[x] - d[x]);
            ++n;
        }
    }
    return n ? sum / n : 0.0;
}

struct Offset {
    int dx = 0, dy = 0;
};

// Best whole offset of b against a within +-r around (cx, cy), mean absolute difference over a
// rectangle of a shrunk so every candidate stays inside b (a and b in the same coordinates).
Offset search(const Plane& a, const Plane& b, int x0, int y0, int w, int h, int cx, int cy, int r, int step) {
    const int rx0 = std::max(x0, std::max(0, -(cx - r))), ry0 = std::max(y0, std::max(0, -(cy - r)));
    const int rx1 = std::min(x0 + w, a.w - std::max(0, cx + r)), ry1 = std::min(y0 + h, a.h - std::max(0, cy + r));
    Offset best{cx, cy};
    if (rx1 - rx0 < 4 || ry1 - ry0 < 4) return best;
    double bestCost = 1e30;
    for (int dy = cy - r; dy <= cy + r; ++dy)
        for (int dx = cx - r; dx <= cx + r; ++dx) {
            double s = 0;
            long n = 0;
            for (int y = ry0; y < ry1; y += step) {
                const float* ra = a.row(y);
                const float* rb = b.row(y + dy) + dx;
                for (int x = rx0; x < rx1; x += step) {
                    s += std::abs(ra[x] - rb[x]);
                    ++n;
                }
            }
            const double c = s / std::max(1L, n) + 0.01 * (std::abs(dx - cx) + std::abs(dy - cy));
            if (c < bestCost) {
                bestCost = c;
                best = {dx, dy};
            }
        }
    return best;
}

// Patch matching: a is the reference tile, b the frame's patch with a border of `pad`, so that
// b(x + pad + d) is aligned to a(x) for the offset d.
double patchCost(const Plane& a, const Plane& b, int pad, int dx, int dy) {
    double s = 0;
    for (int y = 0; y < a.h; ++y) {
        const float* ra = a.row(y);
        const float* rb = b.row(y + pad + dy) + pad + dx;
        for (int x = 0; x < a.w; ++x) s += std::abs(ra[x] - rb[x]);
    }
    return s / (static_cast<double>(a.w) * a.h);
}

// Whole offset within +-r of (cx, cy) with the least mean absolute difference (*cost).
Offset patchSearch(const Plane& a, const Plane& b, int pad, int cx, int cy, int r, double* cost) {
    Offset best{cx, cy};
    double bestCost = 1e30;
    for (int dy = cy - r; dy <= cy + r; ++dy)
        for (int dx = cx - r; dx <= cx + r; ++dx) {
            const double c = patchCost(a, b, pad, dx, dy);
            if (c < bestCost) {
                bestCost = c;
                best = {dx, dy};
            }
        }
    *cost = bestCost;
    return best;
}

// Lucas-Kanade on the patches, from (dx, dy): b(x + pad + d) matches a(x). The normal equations
// get a ridge of 5% of the structure tensor's trace, so a patch with texture in one direction only
// (an edge, bars) moves along that direction and keeps the start in the other. false (d unchanged)
// when the patch is flat or the move runs away.
bool refine(const Plane& a, const Plane& b, int pad, float* dx, float* dy) {
    const float ox = *dx, oy = *dy;
    for (int iteration = 0; iteration < 8; ++iteration) {
        double hxx = 0, hxy = 0, hyy = 0, bx = 0, by = 0;
        for (int y = 0; y < a.h; ++y)
            for (int x = 0; x < a.w; ++x) {
                const float fx = x + pad + *dx, fy = y + pad + *dy;
                const float gx = 0.5f * (sample(b, fx + 1, fy) - sample(b, fx - 1, fy));
                const float gy = 0.5f * (sample(b, fx, fy + 1) - sample(b, fx, fy - 1));
                const float e = a.at(x, y) - sample(b, fx, fy);
                hxx += gx * gx;
                hxy += gx * gy;
                hyy += gy * gy;
                bx += gx * e;
                by += gy * e;
            }
        const double trace = hxx + hyy;
        if (trace < 1e-3 * a.w * a.h) {  // flat
            *dx = ox;
            *dy = oy;
            return false;
        }
        const double ridge = 0.05 * trace;
        const double h11 = hxx + ridge, h22 = hyy + ridge, det = h11 * h22 - hxy * hxy;
        const double ux = (h22 * bx - hxy * by) / det, uy = (h11 * by - hxy * bx) / det;
        *dx += static_cast<float>(ux);
        *dy += static_cast<float>(uy);
        if (std::abs(*dx - ox) > kMaxSubpixel || std::abs(*dy - oy) > kMaxSubpixel) {
            *dx = ox;
            *dy = oy;
            return false;
        }
        if (std::abs(ux) < 0.005 && std::abs(uy) < 0.005) return true;
    }
    return true;
}

template <typename F>
void parallel(int count, int threads, F&& fn) {
    std::vector<std::thread> pool;
    const int n = std::max(1, std::min(threads, count));
    for (int t = 0; t < n; ++t)
        pool.emplace_back([&, t] {
            for (int i = t; i < count; i += n) fn(i);
        });
    for (auto& t : pool) t.join();
}

double meanLevel(const Raw& f, int black) {
    double sum = 0;
    long n = 0;
    for (int y = 0; y + 1 < f.height; y += 16)
        for (int x = 0; x + 1 < f.width; x += 16) {
            const uint16_t* a = f.data + static_cast<size_t>(y) * f.stride + x;
            sum += std::max(0, a[0] + a[1] + a[f.stride] + a[f.stride + 1] - 4 * black);
            ++n;
        }
    return n ? sum / n : 0.0;
}

double median(std::vector<float> v) {
    if (v.empty()) return 0;
    auto mid = v.begin() + static_cast<ptrdiff_t>(v.size() / 2);
    std::nth_element(v.begin(), mid, v.end());
    return *mid;
}

// The per-channel factor (shading x gain / range) on a grid of 8x8 pixel cells, sampled at the
// cell centres like raw2yuv's shading().
struct Scales {
    int cw = 0, ch = 0;
    std::vector<float> v;  // 4 per cell
    float at(int x, int y, int c) const { return v[(static_cast<size_t>(y >> 3) * cw + (x >> 3)) * 4 + c]; }
};

Scales scales(const Balance& b, int width, int height) {
    Scales s;
    s.cw = (width + 7) / 8;
    s.ch = (height + 7) / 8;
    s.v.resize(static_cast<size_t>(s.cw) * s.ch * 4);
    for (int cy = 0; cy < s.ch; ++cy)
        for (int cx = 0; cx < s.cw; ++cx)
            for (int c = 0; c < 4; ++c) {
                float shading = 1.0f;
                if (b.lsc && b.lscWidth >= 2 && b.lscHeight >= 2) {
                    const float x = std::min(cx * 8 + 4.0f, width - 1.0f), y = std::min(cy * 8 + 4.0f, height - 1.0f);
                    const float gx = x * (b.lscWidth - 1) / (width - 1), gy = y * (b.lscHeight - 1) / (height - 1);
                    const int ix = std::min(static_cast<int>(gx), b.lscWidth - 2);
                    const int iy = std::min(static_cast<int>(gy), b.lscHeight - 2);
                    const float fx = gx - ix, fy = gy - iy;
                    const float* m = b.lsc;
                    const int w = b.lscWidth;
                    const float top = m[(iy * w + ix) * 4 + c] * (1 - fx) + m[(iy * w + ix + 1) * 4 + c] * fx;
                    const float bottom = m[((iy + 1) * w + ix) * 4 + c] * (1 - fx) + m[((iy + 1) * w + ix + 1) * 4 + c] * fx;
                    shading = top * (1 - fy) + bottom * fy;
                }
                const float range = std::max(1.0f, b.white - b.black[c]);
                s.v[(static_cast<size_t>(cy) * s.cw + cx) * 4 + c] = shading * b.gains[c] / range;
            }
    return s;
}

}  // namespace

bool superResolve(const std::vector<Raw>& frames, const Balance& balance, Rect crop, const Output& out,
                  Stats* stats, int threads) {
    const auto start = std::chrono::steady_clock::now();
    auto since = [](std::chrono::steady_clock::time_point t) {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t).count();
    };
    const int n = static_cast<int>(std::min<size_t>(frames.size(), kMaxFrames));
    if (n < 1 || !out.data || out.width < 4 || out.height < 4 || (out.width & 1) || (out.height & 1) ||
        out.stride < out.width || out.white < 1)
        return false;
    const int W = frames[0].width & ~1, H = frames[0].height & ~1;
    if (W < 4 * kTile || H < 4 * kTile) return false;
    for (int i = 0; i < n; ++i)
        if (!frames[i].data || (frames[i].width & ~1) != W || (frames[i].height & ~1) != H || frames[i].stride < W)
            return false;
    threads = std::max(1, std::min(threads, 8));
    Stats local;
    Stats& st = stats ? *stats : local;
    st = Stats{};
    st.frames = n;

    // The crop, on whole quads, at least one tile.
    if (crop.width <= 0 || crop.height <= 0) crop = {0, 0, W, H};
    crop.width = std::clamp(crop.width & ~1, kTile, W);
    crop.height = std::clamp(crop.height & ~1, kTile, H);
    crop.x = std::clamp(crop.x & ~1, 0, W - crop.width);
    crop.y = std::clamp(crop.y & ~1, 0, H - crop.height);
    st.zoom = static_cast<double>(out.width) / crop.width;

    // 0. Exposure: the frames within kExposureTolerance of the median frame's level.
    const float blackMean = (balance.black[0] + balance.black[1] + balance.black[2] + balance.black[3]) / 4;
    const int black = std::max(0, static_cast<int>(std::lround(blackMean)));
    std::vector<double> levels(n);
    for (int i = 0; i < n; ++i) levels[i] = meanLevel(frames[i], black);
    std::vector<double> sorted = levels;
    std::nth_element(sorted.begin(), sorted.begin() + n / 2, sorted.end());
    const double medianLevel = std::max(1e-3, sorted[n / 2]);
    std::vector<int> used;
    for (int i = 0; i < n; ++i) {
        const double r = std::max(1e-3, levels[i]) / medianLevel;
        if (r <= kExposureTolerance && r >= 1.0 / kExposureTolerance) used.push_back(i);
    }
    const int m = static_cast<int>(used.size());
    st.used = m;

    // 1. Guides, the reference (most Laplacian energy on the 1/2 quad guide of the crop).
    const int cqx = crop.x / 2, cqy = crop.y / 2, cqw = crop.width / 2, cqh = crop.height / 2;
    Region region;
    region.x = std::max(0, cqx - kMargin);
    region.y = std::max(0, cqy - kMargin);
    region.w = std::min(W / 2, cqx + cqw + kMargin) - region.x;
    region.h = std::min(H / 2, cqy + cqh + kMargin) - region.y;
    const int ox = cqx - region.x, oy = cqy - region.y;  // the crop inside the region, quads
    std::vector<Guide> guides(m);
    std::vector<Plane> g1(m), g2(m), g8(m);
    int ref = 0;
    const auto alignStart = std::chrono::steady_clock::now();
    if (m > 1) {
        std::vector<float> sums;
        const Raw& f0 = frames[used[0]];
        for (int y = crop.y; y + 1 < crop.y + crop.height; y += 8)
            for (int x = crop.x; x + 1 < crop.x + crop.width; x += 8) {
                const uint16_t* a = f0.data + static_cast<size_t>(y) * f0.stride + x;
                sums.push_back(static_cast<float>(std::max(0, a[0] + a[1] + a[f0.stride] + a[f0.stride + 1] - 4 * black)));
            }
        auto pos = sums.begin() + static_cast<ptrdiff_t>(sums.size() * 995 / 1000);
        std::nth_element(sums.begin(), pos, sums.end());
        const double level = std::max(64.0, static_cast<double>(*pos));
        parallel(m, threads, [&](int k) {
            guides[k] = {&frames[used[k]], black, static_cast<float>(255.0 / std::sqrt(level)), W, H};
            g1[k] = guides[k].quads(region);
            g2[k] = down2(g1[k]);
            g8[k] = down2(down2(g2[k]));
            Plane crop2;  // the crop's part of the 1/2 guide
            crop2.resize(cqw / 2, cqh / 2);
            for (int y = 0; y < crop2.h; ++y)
                for (int x = 0; x < crop2.w; ++x) crop2.row(y)[x] = g2[k].at(ox / 2 + x, oy / 2 + y);
            st.sharpness[used[k]] = laplacianEnergy(crop2);
        });
        for (int k = 1; k < m; ++k)
            if (st.sharpness[used[k]] > st.sharpness[used[ref]]) ref = k;
    }
    st.reference = used[ref];

    // 2. Alignment per tile of the crop, in pixels: frame(p + flow) matches the reference at p.
    const int tilesX = (crop.width + kTile - 1) / kTile, tilesY = (crop.height + kTile - 1) / kTile;
    std::vector<std::vector<float>> flowX(m, std::vector<float>(static_cast<size_t>(tilesX) * tilesY, 0.0f));
    std::vector<std::vector<float>> flowY = flowX;
    if (m > 1) {
        parallel(m, threads, [&](int k) {
            if (k == ref) return;
            // Coarse global offset on the quad guides (1/8, then 1/2: 4-pixel steps).
            const Plane &a8 = g8[ref], &b8 = g8[k], &a2 = g2[ref], &b2 = g2[k];
            const int m8 = kSearch8 + 1;
            const Offset o8 = search(a8, b8, m8, m8, a8.w - 2 * m8, a8.h - 2 * m8, 0, 0, kSearch8, 1);
            const int m2 = 4 * kSearch8 + kRefine2 + 1;
            const Offset o2 = search(a2, b2, m2, m2, a2.w - 2 * m2, a2.h - 2 * m2, 4 * o8.dx, 4 * o8.dy, kRefine2, 2);
            // Fine global offset: a central patch of the crop on the sliding guide.
            const int cw = std::min(kGlobalPatch, crop.width), ch = std::min(kGlobalPatch, crop.height);
            const int cx0 = crop.x + (crop.width - cw) / 2, cy0 = crop.y + (crop.height - ch) / 2;
            const int coarseX = 4 * o2.dx, coarseY = 4 * o2.dy;
            const int gpad = kGlobalSearchPx + 4;
            const Plane ga = guides[ref].patch(cx0, cy0, cw, ch);
            const Plane gb = guides[k].patch(cx0 + coarseX - gpad, cy0 + coarseY - gpad, cw + 2 * gpad, ch + 2 * gpad);
            double cost = 0;
            const Offset gp = patchSearch(ga, gb, gpad, 0, 0, kGlobalSearchPx, &cost);
            float gx = static_cast<float>(gp.dx), gy = static_cast<float>(gp.dy);
            refine(ga, gb, gpad, &gx, &gy);
            gx += coarseX;
            gy += coarseY;
            const int rgx = static_cast<int>(std::lround(gx)), rgy = static_cast<int>(std::lround(gy));
            // Per tile: around the global offset; a tile without a clear better match keeps it.
            for (int ty = 0; ty < tilesY; ++ty)
                for (int tx = 0; tx < tilesX; ++tx) {
                    const int px0 = crop.x + tx * kTile, py0 = crop.y + ty * kTile;
                    const int tw = std::min(kTile, crop.x + crop.width - px0), th = std::min(kTile, crop.y + crop.height - py0);
                    const Plane a = guides[ref].patch(px0, py0, tw, th);
                    const Plane b = guides[k].patch(px0 + rgx - kPad, py0 + rgy - kPad, tw + 2 * kPad, th + 2 * kPad);
                    // Start at the global offset; a whole-pixel match much better than it (local
                    // motion, parallax) moves the start there. Then Lucas-Kanade.
                    double best = 0;
                    const Offset p = patchSearch(a, b, kPad, 0, 0, kTileSearchPx, &best);
                    const double atGlobal = patchCost(a, b, kPad, 0, 0);
                    float dx = gx - rgx, dy = gy - rgy;
                    if (best < 0.8 * atGlobal && (p.dx != 0 || p.dy != 0)) {
                        dx = static_cast<float>(p.dx);
                        dy = static_cast<float>(p.dy);
                    }
                    refine(a, b, kPad, &dx, &dy);
                    flowX[k][static_cast<size_t>(ty) * tilesX + tx] = rgx + dx;
                    flowY[k][static_cast<size_t>(ty) * tilesX + tx] = rgy + dy;
                }
        });
        for (int k = 0; k < m; ++k) {
            const double mx = median(flowX[k]), my = median(flowY[k]);
            st.shiftX[used[k]] = mx;
            st.shiftY[used[k]] = my;
            int off = 0;
            for (size_t t = 0; t < flowX[k].size(); ++t)
                off += std::abs(flowX[k][t] - mx) > 0.5 || std::abs(flowY[k][t] - my) > 0.5;
            st.offTiles[used[k]] = static_cast<double>(off) / flowX[k].size();
        }
    }
    // Distinct sub-pixel phases of the burst (see kNarrow).
    {
        bool cell[16] = {};
        for (int k = 0; k < m; ++k) {
            const double px = st.shiftX[used[k]] - 2 * std::floor(st.shiftX[used[k]] / 2);
            const double py = st.shiftY[used[k]] - 2 * std::floor(st.shiftY[used[k]] / 2);
            cell[std::min(3, static_cast<int>(px * 2)) * 4 + std::min(3, static_cast<int>(py * 2))] = true;
        }
        for (bool c : cell) st.phases += c;
    }
    const int phaseCap = bucketOf(static_cast<float>(st.phases));
    // The flow of frame k at reference pixel coordinates relative to the crop: bilinear between
    // the tile centres.
    auto flowAt = [&](int k, float x, float y, float* fx, float* fy) {
        float u = (x - 0.5f * kTile) / kTile, v = (y - 0.5f * kTile) / kTile;
        u = std::clamp(u, 0.0f, static_cast<float>(tilesX - 1));
        v = std::clamp(v, 0.0f, static_cast<float>(tilesY - 1));
        const int iu = std::min(static_cast<int>(u), std::max(0, tilesX - 2));
        const int iv = std::min(static_cast<int>(v), std::max(0, tilesY - 2));
        const int iu1 = std::min(iu + 1, tilesX - 1), iv1 = std::min(iv + 1, tilesY - 1);
        const float a = u - iu, b = v - iv;
        const size_t i00 = static_cast<size_t>(iv) * tilesX + iu, i01 = static_cast<size_t>(iv) * tilesX + iu1;
        const size_t i10 = static_cast<size_t>(iv1) * tilesX + iu, i11 = static_cast<size_t>(iv1) * tilesX + iu1;
        const std::vector<float>& X = flowX[k];
        const std::vector<float>& Y = flowY[k];
        *fx = (X[i00] * (1 - a) + X[i01] * a) * (1 - b) + (X[i10] * (1 - a) + X[i11] * a) * b;
        *fy = (Y[i00] * (1 - a) + Y[i01] * a) * (1 - b) + (Y[i10] * (1 - a) + Y[i11] * a) * b;
    };

    // 3. Robustness weights per frame and crop quad (0..255): the 3x3 means of the reference's and
    // of the aligned frame's sliding guide at the quad centres, against a tolerance of noise plus
    // local contrast, then the minimum over 3x3 (a moving edge takes its neighbours along).
    std::vector<std::vector<uint8_t>> weights(m);
    if (m > 1) {
        std::vector<Plane> warped(m);
        parallel(m, threads, [&](int k) {
            Plane& w = warped[k];
            w.resize(cqw, cqh);
            for (int y = 0; y < cqh; ++y) {
                float* o = w.row(y);
                for (int x = 0; x < cqw; ++x) {
                    float fx = 0, fy = 0;
                    if (k != ref) flowAt(k, 2.0f * x + 1, 2.0f * y + 1, &fx, &fy);
                    o[x] = guides[k].slideAt(crop.x + 2.0f * x + fx, crop.y + 2.0f * y + fy);
                }
            }
        });
        const Plane& R = warped[ref];
        // Noise: the aligned difference (2 sigma^2) and, as a cap against motion, the reference's
        // own horizontal second difference two quads apart (6 sigma^2 on flat areas).
        std::vector<float> diff, lap;
        for (int k = 0; k < m; ++k) {
            if (k == ref) continue;
            for (int y = 0; y < cqh; y += 3)
                for (int x = 0; x < cqw; x += 3) diff.push_back(std::abs(R.at(x, y) - warped[k].at(x, y)));
        }
        for (int y = 0; y < cqh; y += 3)
            for (int x = 1; x + 1 < cqw; x += 3) lap.push_back(std::abs(2 * R.at(x, y) - R.at(x - 1, y) - R.at(x + 1, y)));
        const double aligned = median(diff) * 1.4826 / std::sqrt(2.0);
        const double intra = median(lap) * 1.4826 / std::sqrt(6.0);
        const float sigma = static_cast<float>(std::max(0.5, std::min(aligned, intra > 0 ? intra : aligned)));
        st.noise = sigma;
        auto box = [](const Plane& p, int x, int y) {
            float s = 0;
            for (int j = -1; j <= 1; ++j)
                for (int i = -1; i <= 1; ++i) s += p.at(std::clamp(x + i, 0, p.w - 1), std::clamp(y + j, 0, p.h - 1));
            return s / 9;
        };
        Plane rbox, contrast;
        rbox.resize(cqw, cqh);
        contrast.resize(cqw, cqh);
        for (int y = 0; y < cqh; ++y)
            for (int x = 0; x < cqw; ++x) {
                rbox.row(y)[x] = box(R, x, y);
                const int gx = std::clamp(x, 1, cqw - 2), gy = std::clamp(y, 1, cqh - 2);
                contrast.row(y)[x] =
                        0.5f * (std::abs(R.at(gx + 1, gy) - R.at(gx - 1, gy)) + std::abs(R.at(gx, gy + 1) - R.at(gx, gy - 1)));
            }
        parallel(m, threads, [&](int k) {
            if (k == ref) return;
            std::vector<uint8_t> raw(static_cast<size_t>(cqw) * cqh);
            for (int y = 0; y < cqh; ++y)
                for (int x = 0; x < cqw; ++x) {
                    const float d = std::abs(rbox.at(x, y) - box(warped[k], x, y));
                    const float tol = 0.9f * sigma + 0.1f * contrast.at(x, y);
                    const float w = std::clamp(2.0f - d / tol, 0.0f, 1.0f);
                    raw[static_cast<size_t>(y) * cqw + x] = static_cast<uint8_t>(std::lround(255 * w));
                }
            std::vector<uint8_t>& wk = weights[k];
            wk.resize(raw.size());
            double sum = 0;
            for (int y = 0; y < cqh; ++y)
                for (int x = 0; x < cqw; ++x) {
                    uint8_t v = 255;
                    for (int j = std::max(0, y - 1); j <= std::min(cqh - 1, y + 1); ++j)
                        for (int i = std::max(0, x - 1); i <= std::min(cqw - 1, x + 1); ++i)
                            v = std::min(v, raw[static_cast<size_t>(j) * cqw + i]);
                    wk[static_cast<size_t>(y) * cqw + x] = v;
                    sum += v;
                }
            st.meanWeight[used[k]] = sum / (255.0 * cqw * cqh);
        });
    }
    st.meanWeight[used[ref]] = 1;
    st.alignMilliseconds = since(alignStart);

    // 4. Kernel regression into the output mosaic.
    const auto mergeStart = std::chrono::steady_clock::now();
    const Scales sc = scales(balance, W, H);
    std::vector<float> lut(4 * 3 * (kLutSize + 1));
    for (int b = 0; b < 4; ++b)
        for (int c = 0; c < 3; ++c) {
            const float s = kSigma[c] * kNarrow[b];
            for (int i = 0; i <= kLutSize; ++i)
                lut[(b * 3 + c) * (kLutSize + 1) + i] = std::exp(-(kLutMax * i / kLutSize) / (2 * s * s));
        }
    const float stepX = static_cast<float>(crop.width) / out.width, stepY = static_cast<float>(crop.height) / out.height;
    parallel(out.height, threads, [&](int oyRow) {
        uint16_t* o = out.data + static_cast<size_t>(oyRow) * out.stride;
        const float ry = (oyRow + 0.5f) * stepY;  // reference pixel coordinates, relative to the crop
        const int wy = std::clamp(static_cast<int>(ry * 0.5f), 0, cqh - 1);
        float qx[kMaxFrames], qy[kMaxFrames], rw[kMaxFrames];
        for (int oxCol = 0; oxCol < out.width; ++oxCol) {
            const int colour = colourOf(balance.cfa, oxCol, oyRow);
            const float rx = (oxCol + 0.5f) * stepX;
            const int wx = std::clamp(static_cast<int>(rx * 0.5f), 0, cqw - 1);
            // Where this pixel is in every frame, and how much that frame counts here.
            float count = 0;
            int live = 0;
            for (int k = 0; k < m; ++k) {
                float w = 1.0f, fx = 0, fy = 0;
                if (k != ref) {
                    const uint8_t w8 = weights[k][static_cast<size_t>(wy) * cqw + wx];
                    if (w8 == 0) continue;
                    w = w8 * (1.0f / 255);
                    flowAt(k, rx, ry, &fx, &fy);
                }
                qx[live] = crop.x + rx + fx;
                qy[live] = crop.y + ry + fy;
                rw[live] = w;
                ++live;
                (void)k;
                count += w;
            }
            const int bucket = std::min(bucketOf(count), phaseCap);
            const float* g = lut.data() + (bucket * 3 + colour) * (kLutSize + 1);
            float acc = 0, wsum = 0;
            int frame = 0;
            for (int k = 0; k < m; ++k) {
                if (k != ref && weights[k][static_cast<size_t>(wy) * cqw + wx] == 0) continue;
                const Raw& f = frames[used[k]];
                const float px = qx[frame], py = qy[frame], fw = rw[frame];
                ++frame;
                const int x0 = static_cast<int>(std::floor(px - 0.5f)) - 1, y0 = static_cast<int>(std::floor(py - 0.5f)) - 1;
                for (int y = std::max(0, y0); y <= std::min(H - 1, y0 + 3); ++y) {
                    const uint16_t* row = f.data + static_cast<size_t>(y) * f.stride;
                    const float dy = y + 0.5f - py;
                    for (int x = std::max(0, x0); x <= std::min(W - 1, x0 + 3); ++x) {
                        if (colourOf(balance.cfa, x, y) != colour) continue;
                        const float dx = x + 0.5f - px;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 >= kLutMax) continue;
                        const float w = g[static_cast<int>(d2 * (kLutSize / kLutMax))] * fw;
                        const int c = channelOf(balance.cfa, x, y);
                        acc += w * std::clamp((row[x] - balance.black[c]) * sc.at(x, y, c), 0.0f, 1.0f);
                        wsum += w;
                    }
                }
            }
            const float v = wsum > 1e-6f ? acc / wsum : 0.0f;
            o[oxCol] = static_cast<uint16_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * out.white));
        }
    });
    st.mergeMilliseconds = since(mergeStart);
    st.milliseconds = since(start);
    return true;
}

}  // namespace hyos::rawsr
