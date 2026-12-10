// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame RAW16 burst merge (see rawmerge.h). By At30c, GPL-3.0-or-later.
//
// Everything works on 2x2 Bayer quads: a quad holds one sample of each colour, so shifting a frame
// by whole quads keeps its colour filter phase, and the quad sum (minus black) is a luma.
// 0. Exposure: frames whose mean level is off the burst's median frame (one taken before a manual
//    night exposure took effect) are left out; the rest is merged as below.
// 1. Guide: per frame, the quad sums on a square-root scale (8 bits, normalised by the first
//    frame's 99.5th percentile, so dark scenes still have texture to align on).
// 2. BSS: the reference is the frame with the most Laplacian energy on its 1/4 guide.
// 3. Global alignment: full search of +-4 on the 1/16 guide (+-128 px), refined +-3 on the 1/4.
// 4. Tile alignment: 32x32 quad tiles (64x64 px), +-2 around the global offset on the 1/4 guide,
//    then +-3 quads on the guide (SAD on every second quad). Offsets keep a shifted tile inside.
// 5. Noise: robust (median) spread of the quad-sum difference to the reference, per brightness bin
//    (square-root bins, so the dark end, where a night photo lives, gets most of them).
// 6. Merge: every quad of a frame gets the weight 1 below t0, 0 above t1, linear between; the four
//    samples are (reference + sum w*frame) / (1 + sum w).
#include "rawmerge.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace hyos::rawmerge {
namespace {

constexpr int kTileQ = 32;          // tile side, in quads
constexpr int kGlobalSearch16 = 4;  // on the 1/16 guide (+-128 px)
constexpr int kGlobalRefine4 = 3;   // on the 1/4 guide
constexpr int kTileSearch4 = 2;     // on the 1/4 guide
constexpr int kTileSearch1 = 3;     // on the guide (quads)
constexpr int kBins = 8;

struct Plane {
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    const uint8_t* row(int y) const { return px.data() + static_cast<size_t>(y) * w; }
};

// Sum of the four samples of quad (qx, qy) above black (clamped at 0).
inline uint32_t quadSum(const Raw& f, int qx, int qy, int black) {
    const uint16_t* a = f.data + static_cast<size_t>(2 * qy) * f.stride + 2 * qx;
    const uint16_t* b = a + f.stride;
    int s = a[0] + a[1] + b[0] + b[1] - 4 * black;
    return s > 0 ? static_cast<uint32_t>(s) : 0u;
}

// The 99.5th percentile of the quad sums (every 4th quad), at least 64.
uint32_t brightLevel(const Raw& f, int black, uint32_t maxSum) {
    std::vector<uint32_t> hist(4096, 0);
    uint64_t n = 0;
    const int qw = f.width / 2, qh = f.height / 2;
    for (int qy = 0; qy < qh; qy += 4)
        for (int qx = 0; qx < qw; qx += 4) {
            uint32_t s = quadSum(f, qx, qy, black);
            hist[std::min<uint64_t>(4095, static_cast<uint64_t>(s) * 4095 / std::max(1u, maxSum))]++;
            ++n;
        }
    uint64_t target = n - n / 200, acc = 0;
    for (int k = 0; k < 4096; ++k) {
        acc += hist[k];
        if (acc >= target) return std::max<uint32_t>(64, static_cast<uint32_t>((static_cast<uint64_t>(k) + 1) * maxSum / 4095));
    }
    return std::max<uint32_t>(64, maxSum);
}

Plane guide(const Raw& f, int black, uint32_t level) {
    Plane p;
    p.w = f.width / 2;
    p.h = f.height / 2;
    p.px.resize(static_cast<size_t>(p.w) * p.h);
    // 255 * sqrt(s / level), through a table on s >> shift.
    int shift = 0;
    while ((level >> shift) > 4096) ++shift;
    std::vector<uint8_t> lut(4097 + 1);
    for (size_t k = 0; k < lut.size(); ++k)
        lut[k] = static_cast<uint8_t>(std::min(255.0, std::round(255.0 * std::sqrt(static_cast<double>(k << shift) / level))));
    for (int qy = 0; qy < p.h; ++qy) {
        uint8_t* o = p.px.data() + static_cast<size_t>(qy) * p.w;
        for (int qx = 0; qx < p.w; ++qx) o[qx] = lut[std::min<uint32_t>(4097, quadSum(f, qx, qy, black) >> shift)];
    }
    return p;
}

Plane down2(const Plane& in) {
    Plane p;
    p.w = in.w / 2;
    p.h = in.h / 2;
    p.px.resize(static_cast<size_t>(p.w) * p.h);
    for (int y = 0; y < p.h; ++y) {
        const uint8_t* a = in.row(y * 2);
        const uint8_t* b = in.row(y * 2 + 1);
        uint8_t* o = p.px.data() + static_cast<size_t>(y) * p.w;
        for (int x = 0; x < p.w; ++x)
            o[x] = static_cast<uint8_t>((a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1] + 2) >> 2);
    }
    return p;
}

double laplacianEnergy(const Plane& p) {
    int x0 = std::max(1, p.w / 10), x1 = std::min(p.w - 1, p.w - p.w / 10);
    int y0 = std::max(1, p.h / 10), y1 = std::min(p.h - 1, p.h - p.h / 10);
    uint64_t sum = 0, n = 0;
    for (int y = y0; y < y1; ++y) {
        const uint8_t* u = p.row(y - 1);
        const uint8_t* c = p.row(y);
        const uint8_t* d = p.row(y + 1);
        for (int x = x0; x < x1; ++x) {
            int l = 4 * c[x] - c[x - 1] - c[x + 1] - u[x] - d[x];
            sum += static_cast<uint64_t>(l < 0 ? -l : l);
            ++n;
        }
    }
    return n ? static_cast<double>(sum) / static_cast<double>(n) : 0.0;
}

double sad(const Plane& a, const Plane& b, int x0, int y0, int w, int h, int dx, int dy, int step) {
    uint64_t s = 0, n = 0;
    for (int y = y0; y < y0 + h; y += step) {
        const uint8_t* ra = a.row(y);
        const uint8_t* rb = b.row(y + dy) + dx;
        for (int x = x0; x < x0 + w; x += step) {
            int d = ra[x] - rb[x];
            s += static_cast<uint64_t>(d < 0 ? -d : d);
            ++n;
        }
    }
    return n ? static_cast<double>(s) / static_cast<double>(n) : 1e9;
}

struct Offset {
    int dx = 0, dy = 0;
};

// Best offset of b against a within +-r around (cx, cy), over a rectangle of a that stays inside b
// for every candidate (shrunk when needed).
Offset search(const Plane& a, const Plane& b, int x0, int y0, int w, int h, int cx, int cy, int r, int step) {
    int lo = std::max(0, -(cx - r)), hi = std::max(0, cx + r);
    int top = std::max(0, -(cy - r)), bot = std::max(0, cy + r);
    int rx0 = std::max(x0, lo), ry0 = std::max(y0, top);
    int rx1 = std::min(x0 + w, a.w - hi), ry1 = std::min(y0 + h, a.h - bot);
    Offset best{cx, cy};
    if (rx1 - rx0 < 4 || ry1 - ry0 < 4) return best;
    double bestCost = 1e18;
    for (int dy = cy - r; dy <= cy + r; ++dy)
        for (int dx = cx - r; dx <= cx + r; ++dx) {
            double c = sad(a, b, rx0, ry0, rx1 - rx0, ry1 - ry0, dx, dy, step) +
                       0.01 * (std::abs(dx - cx) + std::abs(dy - cy));
            if (c < bestCost) {
                bestCost = c;
                best = {dx, dy};
            }
        }
    return best;
}

template <typename F>
void parallel(int count, int threads, F&& fn) {
    std::vector<std::thread> pool;
    for (int p = 0; p < threads; ++p)
        pool.emplace_back([&, p] {
            for (int i = p; i < count; i += threads) fn(i, p);
        });
    for (auto& t : pool) t.join();
}

// Mean quad sum above black over every 8th quad.
double meanLevel(const Raw& f, int black) {
    uint64_t sum = 0, n = 0;
    const int qw = f.width / 2, qh = f.height / 2;
    for (int qy = 0; qy < qh; qy += 8)
        for (int qx = 0; qx < qw; qx += 8) {
            sum += quadSum(f, qx, qy, black);
            ++n;
        }
    return n ? static_cast<double>(sum) / static_cast<double>(n) : 0.0;
}

bool mergeKept(const std::vector<Raw>& frames, uint16_t* out, int outStride, float blackLevel, float whiteLevel,
               Stats& st, int threads);

}  // namespace

bool merge(const std::vector<Raw>& frames, uint16_t* out, int outStride, float blackLevel, float whiteLevel,
           Stats* stats, int threads) {
    auto start = std::chrono::steady_clock::now();
    const int n = static_cast<int>(std::min<size_t>(frames.size(), kMaxFrames));
    if (n < 1 || !out) return false;
    for (int i = 0; i < n; ++i)
        if (!frames[i].data) return false;

    // 0. Exposure: keep the frames within kExposureTolerance of the median frame's mean level.
    const int black = std::max(0, static_cast<int>(std::lround(blackLevel)));
    std::vector<double> levels(n);
    for (int i = 0; i < n; ++i) levels[i] = meanLevel(frames[i], black);
    std::vector<double> sorted = levels;
    std::nth_element(sorted.begin(), sorted.begin() + n / 2, sorted.end());
    const double median = std::max(1e-3, sorted[n / 2]);
    std::vector<int> kept;
    std::vector<Raw> keptFrames;
    for (int i = 0; i < n; ++i) {
        double r = std::max(1e-3, levels[i]) / median;
        if (r <= kExposureTolerance && r >= 1.0 / kExposureTolerance) {
            kept.push_back(i);
            keptFrames.push_back(frames[i]);
        }
    }

    Stats inner;
    if (!mergeKept(keptFrames, out, outStride, blackLevel, whiteLevel, inner, threads)) return false;
    Stats local;
    Stats& st = stats ? *stats : local;
    st = Stats{};
    st.frames = n;
    st.dropped = n - static_cast<int>(kept.size());
    st.reference = kept[inner.reference];
    for (int i = 0; i < n; ++i) st.brightness[i] = levels[i] / median;
    for (size_t k = 0; k < kept.size(); ++k) {
        int i = kept[k];
        st.sharpness[i] = inner.sharpness[k];
        st.globalDx[i] = inner.globalDx[k];
        st.globalDy[i] = inner.globalDy[k];
        st.meanWeight[i] = inner.meanWeight[k];
    }
    std::copy(std::begin(inner.noise), std::end(inner.noise), std::begin(st.noise));
    st.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

namespace {

bool mergeKept(const std::vector<Raw>& frames, uint16_t* out, int outStride, float blackLevel, float whiteLevel,
               Stats& st, int threads) {
    auto start = std::chrono::steady_clock::now();
    const int n = static_cast<int>(frames.size());
    if (n < 1) return false;
    const int W = frames[0].width & ~1, H = frames[0].height & ~1;
    const int QW = W / 2, QH = H / 2;
    if (QW < 4 * kTileQ || QH < 4 * kTileQ || outStride < W) return false;
    for (int i = 0; i < n; ++i)
        if (!frames[i].data || (frames[i].width & ~1) != W || (frames[i].height & ~1) != H || frames[i].stride < W)
            return false;
    threads = std::max(1, std::min(threads, 8));
    const int black = std::max(0, static_cast<int>(std::lround(blackLevel)));
    const uint32_t maxSum = static_cast<uint32_t>(4 * std::max(1.0f, whiteLevel - black));

    st = Stats{};
    st.frames = n;

    // 1-2. Guides, pyramids and the reference.
    const uint32_t level = brightLevel(frames[0], black, maxSum);
    std::vector<Plane> g1(n), g4(n), g16(n);
    parallel(n, std::min(n, threads), [&](int i, int) {
        g1[i] = guide(frames[i], black, level);
        g4[i] = down2(down2(g1[i]));
        g16[i] = down2(down2(g4[i]));
        st.sharpness[i] = laplacianEnergy(down2(g1[i]));
    });
    int ref = 0;
    for (int i = 1; i < n; ++i)
        if (st.sharpness[i] > st.sharpness[ref]) ref = i;
    st.reference = ref;
    const Raw& R = frames[ref];

    if (n == 1) {
        for (int y = 0; y < H; ++y)
            std::memcpy(out + static_cast<size_t>(y) * outStride, R.data + static_cast<size_t>(y) * R.stride,
                        static_cast<size_t>(W) * 2);
        st.meanWeight[0] = 1;
        st.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        return true;
    }

    // 3-4. Global and tile alignment, in quads.
    const int tilesX = (QW + kTileQ - 1) / kTileQ, tilesY = (QH + kTileQ - 1) / kTileQ;
    std::vector<std::vector<Offset>> tiles(n, std::vector<Offset>(static_cast<size_t>(tilesX) * tilesY));
    std::vector<Offset> global(n);
    parallel(n, std::min(n, threads), [&](int i, int) {
        if (i == ref) return;
        const Plane &a16 = g16[ref], &b16 = g16[i], &a4 = g4[ref], &b4 = g4[i], &a1 = g1[ref], &b1 = g1[i];
        int m16 = kGlobalSearch16 + 1;
        Offset o16 = search(a16, b16, m16, m16, a16.w - 2 * m16, a16.h - 2 * m16, 0, 0, kGlobalSearch16, 1);
        int m4 = 4 * kGlobalSearch16 + kGlobalRefine4 + 1;
        Offset o4g = search(a4, b4, m4, m4, a4.w - 2 * m4, a4.h - 2 * m4, 4 * o16.dx, 4 * o16.dy, kGlobalRefine4, 2);
        global[i] = {4 * o4g.dx, 4 * o4g.dy};
        for (int ty = 0; ty < tilesY; ++ty)
            for (int tx = 0; tx < tilesX; ++tx) {
                int x0 = tx * kTileQ, y0 = ty * kTileQ;
                int tw = std::min(kTileQ, QW - x0), th = std::min(kTileQ, QH - y0);
                int sx0 = std::max(0, x0 / 4 - 4), sy0 = std::max(0, y0 / 4 - 4);
                int sw = std::min(a4.w, (x0 + tw) / 4 + 4) - sx0, sh = std::min(a4.h, (y0 + th) / 4 + 4) - sy0;
                Offset o4 = search(a4, b4, sx0, sy0, sw, sh, o4g.dx, o4g.dy, kTileSearch4, 1);
                Offset o = search(a1, b1, x0, y0, tw, th, 4 * o4.dx, 4 * o4.dy, kTileSearch1, 2);
                o.dx = std::clamp(o.dx, -x0, QW - (x0 + tw));
                o.dy = std::clamp(o.dy, -y0, QH - (y0 + th));
                tiles[i][static_cast<size_t>(ty) * tilesX + tx] = o;
            }
    });
    // Reported: the median tile offset (the global search only has a 4-quad resolution).
    for (int i = 0; i < n; ++i) {
        std::vector<int> xs, ys;
        for (const Offset& o : tiles[i]) xs.push_back(o.dx), ys.push_back(o.dy);
        std::nth_element(xs.begin(), xs.begin() + static_cast<ptrdiff_t>(xs.size() / 2), xs.end());
        std::nth_element(ys.begin(), ys.begin() + static_cast<ptrdiff_t>(ys.size() / 2), ys.end());
        st.globalDx[i] = 2 * xs[xs.size() / 2];
        st.globalDy[i] = 2 * ys[ys.size() / 2];
    }

    // 5. Noise per brightness bin (square-root bins of the reference quad sum against `level`).
    auto binOf = [&](uint32_t s) {
        double r = std::sqrt(static_cast<double>(s) / level);
        return std::min(kBins - 1, static_cast<int>(r * kBins));
    };
    std::vector<std::vector<uint32_t>> diffs(kBins);
    for (int i = 0; i < n; ++i) {
        if (i == ref) continue;
        const Raw& F = frames[i];
        for (int ty = 0; ty < tilesY; ++ty)
            for (int tx = 0; tx < tilesX; ++tx) {
                Offset o = tiles[i][static_cast<size_t>(ty) * tilesX + tx];
                int x0 = tx * kTileQ, y0 = ty * kTileQ;
                int x1 = std::min(QW, x0 + kTileQ), y1 = std::min(QH, y0 + kTileQ);
                for (int qy = y0; qy < y1; qy += 4)
                    for (int qx = x0; qx < x1; qx += 4) {
                        uint32_t rs = quadSum(R, qx, qy, black), fs = quadSum(F, qx + o.dx, qy + o.dy, black);
                        diffs[binOf(rs)].push_back(rs > fs ? rs - fs : fs - rs);
                    }
            }
    }
    auto median = [](std::vector<uint32_t>& v) -> double {
        if (v.size() < 200) return -1;
        auto mid = v.begin() + static_cast<ptrdiff_t>(v.size() / 2);
        std::nth_element(v.begin(), mid, v.end());
        return *mid;
    };
    std::vector<uint32_t> all;
    for (auto& d : diffs) all.insert(all.end(), d.begin(), d.end());
    double global1 = std::max(1.0, median(all) * 1.4826);
    // The same noise from the reference alone: the horizontal second difference of the quad sums
    // (variance 6 sigma^2 on flat areas, against 2 sigma^2 for a frame difference). Texture only
    // raises it, so it caps the estimate above, which a misaligned frame or a moving scene would
    // otherwise inflate until everything merges.
    std::vector<std::vector<uint32_t>> lap(kBins);
    for (int qy = 0; qy < QH; qy += 3)
        for (int qx = 1; qx + 1 < QW; qx += 3) {
            int64_t c = quadSum(R, qx, qy, black);
            int64_t d = static_cast<int64_t>(quadSum(R, qx - 1, qy, black)) + quadSum(R, qx + 1, qy, black) - 2 * c;
            lap[binOf(static_cast<uint32_t>(c))].push_back(static_cast<uint32_t>(d < 0 ? -d : d));
        }
    std::vector<uint32_t> lapAll;
    for (auto& d : lap) lapAll.insert(lapAll.end(), d.begin(), d.end());
    double intra1 = std::max(1.0, median(lapAll) * 1.4826 / std::sqrt(3.0));
    for (int b = 0; b < kBins; ++b) {
        double m = median(diffs[b]);
        // Capped at twice the global value: a bin mostly covered by moving content gives a median
        // of motion, not noise (the same guard as the YUV merge).
        double aligned = m < 0 ? global1 : std::clamp(m * 1.4826, 1.0, 2.0 * global1);
        double l = median(lap[b]);
        double intra = l < 0 ? intra1 : std::max(1.0, l * 1.4826 / std::sqrt(3.0));
        st.noise[b] = std::min(aligned, intra);
    }
    uint32_t t0q[kBins], t1q[kBins];
    for (int b = 0; b < kBins; ++b) {
        t0q[b] = static_cast<uint32_t>(std::lround(1.5 * st.noise[b] + 4.0));
        t1q[b] = static_cast<uint32_t>(std::lround(4.0 * st.noise[b] + 8.0));
        if (t1q[b] <= t0q[b]) t1q[b] = t0q[b] + 1;
    }
    // Bin lookup on the quad sum: the upper bound of each bin.
    uint32_t binTop[kBins];
    for (int b = 0; b < kBins; ++b) {
        double r = static_cast<double>(b + 1) / kBins;
        binTop[b] = b == kBins - 1 ? UINT32_MAX : static_cast<uint32_t>(r * r * level);
    }

    // 6. Merge, by rows of tiles across the threads.
    std::vector<double> weightSum(static_cast<size_t>(n) * threads, 0.0);
    std::vector<uint64_t> quadCount(threads, 0);
    parallel(tilesY, threads, [&](int ty, int part) {
        double* wsum = weightSum.data() + static_cast<size_t>(part) * n;
        uint64_t quads = 0;
        for (int tx = 0; tx < tilesX; ++tx) {
            int x0 = tx * kTileQ, y0 = ty * kTileQ;
            int x1 = std::min(QW, x0 + kTileQ), y1 = std::min(QH, y0 + kTileQ);
            const uint16_t* base[kMaxFrames];
            int strides[kMaxFrames];
            for (int i = 0; i < n; ++i) {
                Offset o = tiles[i][static_cast<size_t>(ty) * tilesX + tx];
                strides[i] = frames[i].stride;
                base[i] = frames[i].data + static_cast<ptrdiff_t>(2 * o.dy) * strides[i] + 2 * o.dx;
            }
            for (int qy = y0; qy < y1; ++qy) {
                const uint16_t* r0 = R.data + static_cast<size_t>(2 * qy) * R.stride;
                const uint16_t* r1 = r0 + R.stride;
                uint16_t* o0 = out + static_cast<size_t>(2 * qy) * outStride;
                uint16_t* o1 = o0 + outStride;
                for (int qx = x0; qx < x1; ++qx) {
                    int x = 2 * qx;
                    uint32_t ra = r0[x], rb = r0[x + 1], rc = r1[x], rd = r1[x + 1];
                    int rsi = static_cast<int>(ra + rb + rc + rd) - 4 * black;
                    uint32_t rs = rsi > 0 ? static_cast<uint32_t>(rsi) : 0u;
                    int bin = 0;
                    while (rs > binTop[bin]) ++bin;
                    uint32_t t0 = t0q[bin], t1 = t1q[bin];
                    // Q8 weights: the reference has 256.
                    uint64_t aa = 256ull * ra, ab = 256ull * rb, ac = 256ull * rc, ad = 256ull * rd;
                    uint32_t wt = 256;
                    for (int i = 0; i < n; ++i) {
                        if (i == ref) continue;
                        const uint16_t* q0 = base[i] + static_cast<size_t>(2 * qy) * strides[i] + x;
                        const uint16_t* q1 = q0 + strides[i];
                        uint32_t fa = q0[0], fb = q0[1], fc = q1[0], fd = q1[1];
                        int fsi = static_cast<int>(fa + fb + fc + fd) - 4 * black;
                        uint32_t fs = fsi > 0 ? static_cast<uint32_t>(fsi) : 0u;
                        uint32_t d = rs > fs ? rs - fs : fs - rs;
                        if (d >= t1) continue;
                        uint32_t w = d <= t0 ? 256u : (256u * (t1 - d)) / (t1 - t0);
                        aa += static_cast<uint64_t>(w) * fa;
                        ab += static_cast<uint64_t>(w) * fb;
                        ac += static_cast<uint64_t>(w) * fc;
                        ad += static_cast<uint64_t>(w) * fd;
                        wt += w;
                        wsum[i] += w / 256.0;
                    }
                    uint32_t half = wt / 2;
                    o0[x] = static_cast<uint16_t>((aa + half) / wt);
                    o0[x + 1] = static_cast<uint16_t>((ab + half) / wt);
                    o1[x] = static_cast<uint16_t>((ac + half) / wt);
                    o1[x + 1] = static_cast<uint16_t>((ad + half) / wt);
                    ++quads;
                }
            }
        }
        quadCount[part] += quads;
    });
    uint64_t quads = 0;
    for (uint64_t q : quadCount) quads += q;
    for (int i = 0; i < n; ++i) {
        double s = 0;
        for (int p = 0; p < threads; ++p) s += weightSum[static_cast<size_t>(p) * n + i];
        st.meanWeight[i] = i == ref ? 1.0 : (quads ? s / static_cast<double>(quads) : 0.0);
    }
    st.milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

}  // namespace
}  // namespace hyos::rawmerge
