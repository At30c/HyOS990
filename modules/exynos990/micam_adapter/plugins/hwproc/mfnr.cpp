// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame noise reduction (see mfnr.h). By At30c, GPL-3.0-or-later.
//
// 0. Exposure: frames whose mean luma is off the burst's median frame are left out (merge, below).
// 1. BSS: the reference is the frame with the most Laplacian energy on its 1/4 luma.
// 2. Global alignment per frame: full search of +-6 px on the 1/16 luma, refined by +-3 px on 1/4.
// 3. Tile alignment: 64x64 luma tiles, +-2 px around the global offset on 1/4, then +-3 px at full
//    resolution (SAD on every second pixel). Offsets are clamped so a shifted tile stays inside.
// 3b. With a Warper (the GDC): sub-pixel tile offsets, a smooth 33x33 field per frame, the frames warped
//    by it and the tiles left with their integer residual (warpFrames).
// 4. Noise: robust (median) spread of the 2x2 block difference to the reference, per brightness bin.
// 5. Merge: every 2x2 luma block (and its chroma sample) of a frame gets the weight
//    1 below t0, 0 above t1, linear between, with t0/t1 from the noise of its brightness bin; the
//    result is (reference + sum w*frame) / (1 + sum w).
// The full-resolution step of 3 and step 5 try the Accelerator first (mfnr_cl.cpp, the same
// integer arithmetic; mfnr_kernels.cl), per frame and per merge; any refusal falls back to the CPU.
#include "mfnr.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace hyos::mfnr {
namespace {

constexpr int kTile = 64;
constexpr int kGlobalSearch16 = 6;  // on 1/16
constexpr int kGlobalRefine4 = 3;   // on 1/4
constexpr int kTileSearch4 = 2;     // on 1/4
constexpr int kTileSearch1 = 3;     // full resolution

struct Plane {
    std::vector<uint8_t> px;
    int w = 0, h = 0;
    const uint8_t* row(int y) const { return px.data() + static_cast<size_t>(y) * w; }
};

Plane down4(const Image& f) {
    Plane p;
    p.w = f.width / 4;
    p.h = f.height / 4;
    p.px.resize(static_cast<size_t>(p.w) * p.h);
    for (int y = 0; y < p.h; ++y) {
        const uint8_t* r[4];
        for (int k = 0; k < 4; ++k) r[k] = f.y + static_cast<size_t>(y * 4 + k) * f.stride;
        uint8_t* o = p.px.data() + static_cast<size_t>(y) * p.w;
        for (int x = 0; x < p.w; ++x) {
            int s = 0;
            for (int k = 0; k < 4; ++k) {
                const uint8_t* q = r[k] + x * 4;
                s += q[0] + q[1] + q[2] + q[3];
            }
            o[x] = static_cast<uint8_t>((s + 8) >> 4);
        }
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
    // The central 80%: the borders carry vignetting and lens softness.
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

// Sum of |a[x, y] - b[x + dx, y + dy]| over the rectangle, every step pixels. The caller keeps every
// position inside both planes.
uint64_t sad(const uint8_t* a, int as, const uint8_t* b, int bs, int x0, int y0, int w, int h, int dx, int dy,
             int step) {
    uint64_t s = 0;
    for (int y = y0; y < y0 + h; y += step) {
        const uint8_t* ra = a + static_cast<size_t>(y) * as;
        const uint8_t* rb = b + static_cast<size_t>(y + dy) * bs + dx;
        for (int x = x0; x < x0 + w; x += step) {
            int d = ra[x] - rb[x];
            s += static_cast<uint64_t>(d < 0 ? -d : d);
        }
    }
    return s;
}

// Best offset of b against a within +-r around (cx, cy), over a rectangle of a that stays inside b
// for every candidate (the rectangle is shrunk when needed). Cost: the mean absolute difference plus
// 0.01 per pixel of distance from the prediction (a slight preference for it breaks ties on flat
// areas), compared exactly in integers: every candidate uses the same rectangle, so with n samples
// mean + 0.01 * distance orders as 100 * sum + n * distance (the accelerator compares the same way).
Offset search(const uint8_t* a, int as, const uint8_t* b, int bs, int pw, int ph, int x0, int y0, int w, int h,
              int cx, int cy, int r, int step) {
    int lo = std::max({0, -(cx - r)}), hi = std::max({0, cx + r});
    int top = std::max({0, -(cy - r)}), bot = std::max({0, cy + r});
    int rx0 = std::max(x0, lo), ry0 = std::max(y0, top);
    int rx1 = std::min(x0 + w, pw - hi), ry1 = std::min(y0 + h, ph - bot);
    Offset best{cx, cy};
    if (rx1 - rx0 < 4 || ry1 - ry0 < 4) return best;
    const uint64_t samples = static_cast<uint64_t>((ry1 - ry0 + step - 1) / step) * ((rx1 - rx0 + step - 1) / step);
    uint64_t bestCost = UINT64_MAX;
    for (int dy = cy - r; dy <= cy + r; ++dy) {
        for (int dx = cx - r; dx <= cx + r; ++dx) {
            const uint64_t c = 100 * sad(a, as, b, bs, rx0, ry0, rx1 - rx0, ry1 - ry0, dx, dy, step) +
                               samples * static_cast<uint64_t>(std::abs(dx - cx) + std::abs(dy - cy));
            if (c < bestCost) {
                bestCost = c;
                best = {dx, dy};
            }
        }
    }
    return best;
}

struct FrameAlign {
    Offset global;                // full resolution
    std::vector<Offset> tiles;    // full resolution, row-major
};

// Sum of squared luma differences of the tile at (x0, y0, w, h) of a against b moved by (dx, dy), on
// every second pixel of the part that stays inside b.
uint64_t ssd(const Image& a, const Image& b, int x0, int y0, int w, int h, int dx, int dy) {
    const int xa = std::max(x0, -dx), ya = std::max(y0, -dy);
    const int xb = std::min(x0 + w, a.width - dx), yb = std::min(y0 + h, a.height - dy);
    uint64_t s = 0;
    for (int y = ya; y < yb; y += 2) {
        const uint8_t* ra = a.y + static_cast<size_t>(y) * a.stride;
        const uint8_t* rb = b.y + static_cast<size_t>(y + dy) * b.stride + dx;
        for (int x = xa; x < xb; x += 2) {
            const int d = ra[x] - rb[x];
            s += static_cast<uint64_t>(d * d);
        }
    }
    return s;
}

// Vertex of the parabola through the costs at -1, 0 and +1 (0 when they do not curve up), within half a
// pixel.
double vertex(uint64_t minus, uint64_t centre, uint64_t plus) {
    const double den = static_cast<double>(minus) - 2.0 * centre + static_cast<double>(plus);
    if (den <= 0) return 0.0;
    return std::clamp(0.5 * (static_cast<double>(minus) - static_cast<double>(plus)) / den, -0.5, 0.5);
}

double median(std::vector<double>& v) {
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
}

// Bilinear value of a field at (x, y) of a W x H frame.
void fieldAt(const Field& f, int W, int H, double x, double y, double* dx, double* dy) {
    const double gx = std::clamp(x * 32.0 / W, 0.0, 32.0), gy = std::clamp(y * 32.0 / H, 0.0, 32.0);
    const int j = std::min(31, static_cast<int>(gx)), i = std::min(31, static_cast<int>(gy));
    const double fx = gx - j, fy = gy - i;
    auto mix = [&](const float (*g)[kFieldSize]) {
        const double top = g[i][j] * (1 - fx) + g[i][j + 1] * fx;
        const double bottom = g[i + 1][j] * (1 - fx) + g[i + 1][j + 1] * fx;
        return top * (1 - fy) + bottom * fy;
    };
    *dx = mix(f.dx);
    *dy = mix(f.dy);
}

// 3b. Sub-pixel warp. Each tile offset gets a fraction of a pixel from the parabola through the SSD at
// its neighbours; every frame gets a smooth field of them on the warper's 33x33 grid (the median of the
// 3x3 tiles around each point, which leaves out a tile of moving content); the warper resamples the
// frames by their fields, and each tile keeps only the integer residual of its offset against the
// field at its centre (local motion the grid is too coarse for). False when the warper refuses: the
// frames and the integer offsets stay as they were.
bool warpFrames(const std::vector<Image>& frames, int ref, int tilesX, int tilesY, std::vector<FrameAlign>& align,
                Warper* warper, int threads, std::vector<Image>& src, Stats& st) {
    const int n = static_cast<int>(frames.size());
    const int W = frames[0].width, H = frames[0].height;
    const size_t tiles = static_cast<size_t>(tilesX) * tilesY;
    std::vector<std::vector<double>> fx(n), fy(n);  // sub-pixel offsets per tile
    std::vector<Field> fields(n);
    std::vector<int> which;
    std::vector<double> fraction(n, 0.0);
    {
        std::vector<std::thread> pool;
        for (int i = 0; i < n; ++i) {
            if (i == ref) continue;
            which.push_back(i);
            pool.emplace_back([&, i] {
                const Image& R = frames[ref];
                const Image& F = frames[i];
                fx[i].resize(tiles);
                fy[i].resize(tiles);
                double frac = 0;
                for (int ty = 0; ty < tilesY; ++ty)
                    for (int tx = 0; tx < tilesX; ++tx) {
                        const size_t t = static_cast<size_t>(ty) * tilesX + tx;
                        const int x0 = tx * kTile, y0 = ty * kTile;
                        const int tw = std::min(kTile, W - x0), th = std::min(kTile, H - y0);
                        const Offset o = align[i].tiles[t];
                        const uint64_t c = ssd(R, F, x0, y0, tw, th, o.dx, o.dy);
                        const double ex = vertex(ssd(R, F, x0, y0, tw, th, o.dx - 1, o.dy), c,
                                                 ssd(R, F, x0, y0, tw, th, o.dx + 1, o.dy));
                        const double ey = vertex(ssd(R, F, x0, y0, tw, th, o.dx, o.dy - 1), c,
                                                 ssd(R, F, x0, y0, tw, th, o.dx, o.dy + 1));
                        fx[i][t] = o.dx + ex;
                        fy[i][t] = o.dy + ey;
                        frac += std::abs(ex) + std::abs(ey);
                    }
                fraction[i] = frac / (2.0 * tiles);
                // The field: the median of the 3x3 tiles around each grid point.
                std::vector<double> vx, vy;
                for (int a = 0; a < kFieldSize; ++a)
                    for (int b = 0; b < kFieldSize; ++b) {
                        const int cx = std::clamp(static_cast<int>(b * W / 32.0 / kTile), 0, tilesX - 1);
                        const int cy = std::clamp(static_cast<int>(a * H / 32.0 / kTile), 0, tilesY - 1);
                        vx.clear();
                        vy.clear();
                        for (int ty = std::max(0, cy - 1); ty <= std::min(tilesY - 1, cy + 1); ++ty)
                            for (int tx = std::max(0, cx - 1); tx <= std::min(tilesX - 1, cx + 1); ++tx) {
                                vx.push_back(fx[i][static_cast<size_t>(ty) * tilesX + tx]);
                                vy.push_back(fy[i][static_cast<size_t>(ty) * tilesX + tx]);
                            }
                        fields[i].dx[a][b] = static_cast<float>(median(vx));
                        fields[i].dy[a][b] = static_cast<float>(median(vy));
                    }
            });
        }
        for (auto& t : pool) t.join();
    }
    (void)threads;
    std::vector<Image> warped;
    if (!warper->warp(frames, which, fields, warped) || warped.size() != frames.size()) return false;
    for (int i : which) {
        if (warped[i].width != W || warped[i].height != H || !warped[i].y || !warped[i].uv) return false;
    }
    double frac = 0;
    for (int i : which) {
        src[i] = warped[i];
        frac += fraction[i];
        for (int ty = 0; ty < tilesY; ++ty)
            for (int tx = 0; tx < tilesX; ++tx) {
                const size_t t = static_cast<size_t>(ty) * tilesX + tx;
                const int x0 = tx * kTile, y0 = ty * kTile;
                const int tw = std::min(kTile, W - x0), th = std::min(kTile, H - y0);
                double dx, dy;
                fieldAt(fields[i], W, H, x0 + tw / 2.0, y0 + th / 2.0, &dx, &dy);
                Offset& o = align[i].tiles[t];
                o.dx = std::clamp(static_cast<int>(std::lround(fx[i][t] - dx)), -x0, W - (x0 + tw));
                o.dy = std::clamp(static_cast<int>(std::lround(fy[i][t] - dy)), -y0, H - (y0 + th));
            }
    }
    st.subpixel = which.empty() ? 0 : frac / which.size();
    return true;
}

}  // namespace

int sharpest(const std::vector<Image>& frames, double* scores) {
    int best = 0;
    double bestScore = -1;
    for (size_t i = 0; i < frames.size(); ++i) {
        double s = laplacianEnergy(down4(frames[i]));
        if (scores) scores[i] = s;
        if (s > bestScore) {
            bestScore = s;
            best = static_cast<int>(i);
        }
    }
    return best;
}

static bool mergeAll(const std::vector<Image>& frames, const Image& out, Stats* stats, int threads, Accelerator* accelerator,
                     Warper* warper) {
    auto start = std::chrono::steady_clock::now();
    const int n = static_cast<int>(std::min<size_t>(frames.size(), kMaxFrames));
    if (n < 1) return false;
    const int W = out.width, H = out.height;
    if (W < 4 * kTile || H < 4 * kTile || (W & 1) || (H & 1)) return false;
    for (int i = 0; i < n; ++i)
        if (frames[i].width != W || frames[i].height != H || !frames[i].y || !frames[i].uv) return false;
    threads = std::max(1, std::min(threads, 8));

    Stats local;
    Stats& st = stats ? *stats : local;
    st = Stats{};
    st.frames = n;

    // 1. Pyramids and the reference.
    std::vector<Plane> p4(n), p16(n);
    {
        std::vector<std::thread> pool;
        for (int i = 0; i < n; ++i)
            pool.emplace_back([&, i] {
                p4[i] = down4(frames[i]);
                p16[i] = down2(down2(p4[i]));
                st.sharpness[i] = laplacianEnergy(p4[i]);
            });
        for (auto& t : pool) t.join();
    }
    int ref = 0;
    for (int i = 1; i < n; ++i)
        if (st.sharpness[i] > st.sharpness[ref]) ref = i;
    st.reference = ref;
    const Image& R = frames[ref];

    auto copyRef = [&] {
        for (int y = 0; y < H; ++y) std::memcpy(out.y + static_cast<size_t>(y) * out.stride, R.y + static_cast<size_t>(y) * R.stride, W);
        for (int y = 0; y < H / 2; ++y)
            std::memcpy(out.uv + static_cast<size_t>(y) * out.uvStride, R.uv + static_cast<size_t>(y) * R.uvStride, W);
    };
    if (n == 1) {
        copyRef();
        st.meanWeight[0] = 1;
        return true;
    }

    // 2-3. Global and tile alignment.
    const int tilesX = (W + kTile - 1) / kTile, tilesY = (H + kTile - 1) / kTile;
    std::vector<FrameAlign> align(n);
    {
        std::vector<std::thread> pool;
        for (int i = 0; i < n; ++i) {
            if (i == ref) {
                align[i].tiles.assign(static_cast<size_t>(tilesX) * tilesY, Offset{});
                continue;
            }
            pool.emplace_back([&, i] {
                const Plane &a16 = p16[ref], &b16 = p16[i], &a4 = p4[ref], &b4 = p4[i];
                int m16 = kGlobalSearch16 + 1;
                Offset g16 = search(a16.px.data(), a16.w, b16.px.data(), b16.w, a16.w, a16.h, m16, m16,
                                    a16.w - 2 * m16, a16.h - 2 * m16, 0, 0, kGlobalSearch16, 1);
                int m4 = 4 * kGlobalSearch16 + kGlobalRefine4 + 1;
                Offset g4 = search(a4.px.data(), a4.w, b4.px.data(), b4.w, a4.w, a4.h, m4, m4, a4.w - 2 * m4,
                                   a4.h - 2 * m4, 4 * g16.dx, 4 * g16.dy, kGlobalRefine4, 2);
                align[i].global = {4 * g4.dx, 4 * g4.dy};
                // The prediction of each tile from 1/4 (the tile with a 4 px margin), refined below.
                align[i].tiles.resize(static_cast<size_t>(tilesX) * tilesY);
                for (int ty = 0; ty < tilesY; ++ty) {
                    for (int tx = 0; tx < tilesX; ++tx) {
                        int x0 = tx * kTile, y0 = ty * kTile;
                        int tw = std::min(kTile, W - x0), th = std::min(kTile, H - y0);
                        int sx0 = std::max(0, x0 / 4 - 4), sy0 = std::max(0, y0 / 4 - 4);
                        int sw = std::min(a4.w, (x0 + tw) / 4 + 4) - sx0, sh = std::min(a4.h, (y0 + th) / 4 + 4) - sy0;
                        Offset o4 = search(a4.px.data(), a4.w, b4.px.data(), b4.w, a4.w, a4.h, sx0, sy0, sw, sh,
                                           g4.dx, g4.dy, kTileSearch4, 1);
                        align[i].tiles[static_cast<size_t>(ty) * tilesX + tx] = {4 * o4.dx, 4 * o4.dy};
                    }
                }
            });
        }
        for (auto& t : pool) t.join();
    }
    // Full resolution (+-3 px, SAD on every second pixel): the accelerator, else the CPU.
    {
        std::vector<int> cpu;
        int accelerated = 0;
        for (int i = 0; i < n; ++i) {
            if (i == ref) continue;
            std::vector<Offset> aligned;
            if (accelerator != nullptr &&
                accelerator->alignTiles(R, frames[i], kTile, kTileSearch1, align[i].tiles, aligned) &&
                aligned.size() == align[i].tiles.size()) {
                align[i].tiles = std::move(aligned);
                ++accelerated;
            } else {
                cpu.push_back(i);
            }
        }
        st.acceleratedAlign = accelerated == n - 1;
        std::vector<std::thread> pool;
        for (int i : cpu)
            pool.emplace_back([&, i] {
                for (int ty = 0; ty < tilesY; ++ty)
                    for (int tx = 0; tx < tilesX; ++tx) {
                        int x0 = tx * kTile, y0 = ty * kTile;
                        int tw = std::min(kTile, W - x0), th = std::min(kTile, H - y0);
                        Offset& o = align[i].tiles[static_cast<size_t>(ty) * tilesX + tx];
                        o = search(R.y, R.stride, frames[i].y, frames[i].stride, W, H, x0, y0, tw, th, o.dx, o.dy,
                                   kTileSearch1, 2);
                    }
            });
        for (auto& t : pool) t.join();
        // Keep the whole shifted tile inside the frame.
        for (int i = 0; i < n; ++i) {
            if (i == ref) continue;
            for (int ty = 0; ty < tilesY; ++ty)
                for (int tx = 0; tx < tilesX; ++tx) {
                    int x0 = tx * kTile, y0 = ty * kTile;
                    int tw = std::min(kTile, W - x0), th = std::min(kTile, H - y0);
                    Offset& o = align[i].tiles[static_cast<size_t>(ty) * tilesX + tx];
                    o.dx = std::clamp(o.dx, -x0, W - (x0 + tw));
                    o.dy = std::clamp(o.dy, -y0, H - (y0 + th));
                }
        }
    }
    for (int i = 0; i < n; ++i) {
        st.globalDx[i] = align[i].global.dx;
        st.globalDy[i] = align[i].global.dy;
    }

    // 3b. The sub-pixel warp: steps 4 and 5 then read src (the warped frames, the reference as it is).
    std::vector<Image> src(frames.begin(), frames.begin() + n);
    if (warper != nullptr) {
        const auto warpStart = std::chrono::steady_clock::now();
        const std::vector<Image> used(frames.begin(), frames.begin() + n);
        st.warped = warpFrames(used, ref, tilesX, tilesY, align, warper, threads, src, st);
        st.warpMilliseconds =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - warpStart).count();
    }

    // 4. Noise per brightness bin: median of |2x2 mean difference| on a sample of blocks.
    // Histogram of the difference in quarter levels (0..1023).
    std::vector<std::vector<uint32_t>> hist(8, std::vector<uint32_t>(1024, 0));
    for (int i = 0; i < n; ++i) {
        if (i == ref) continue;
        const Image& F = src[i];
        for (int ty = 0; ty < tilesY; ++ty)
            for (int tx = 0; tx < tilesX; ++tx) {
                Offset o = align[i].tiles[static_cast<size_t>(ty) * tilesX + tx];
                int x0 = tx * kTile, y0 = ty * kTile;
                int x1 = std::min(W, x0 + kTile), y1 = std::min(H, y0 + kTile);
                for (int y = y0; y + 1 < y1; y += 8)
                    for (int x = x0; x + 1 < x1; x += 8) {
                        const uint8_t* r0 = R.y + static_cast<size_t>(y) * R.stride + x;
                        const uint8_t* r1 = r0 + R.stride;
                        const uint8_t* f0 = F.y + static_cast<size_t>(y + o.dy) * F.stride + x + o.dx;
                        const uint8_t* f1 = f0 + F.stride;
                        int rs = r0[0] + r0[1] + r1[0] + r1[1];
                        int fs = f0[0] + f0[1] + f1[0] + f1[1];
                        int d = std::abs(rs - fs);  // 4x the mean difference = quarter levels
                        hist[std::min(7, rs >> 7)][std::min(1023, d)]++;
                    }
            }
    }
    double all = 0;
    {
        std::vector<uint32_t> total(1024, 0);
        for (auto& h : hist)
            for (int k = 0; k < 1024; ++k) total[k] += h[k];
        auto median = [](const std::vector<uint32_t>& h) -> double {
            uint64_t count = 0;
            for (uint32_t v : h) count += v;
            if (count < 200) return -1;
            uint64_t half = count / 2, acc = 0;
            for (int k = 0; k < 1024; ++k) {
                acc += h[k];
                if (acc >= half) return k / 4.0;
            }
            return 255;
        };
        all = std::max(0.5, median(total) * 1.4826);
        for (int b = 0; b < 8; ++b) {
            double m = median(hist[b]);
            // A bin covered mostly by moving content (a bright object in one frame only) gives a
            // median of motion, not noise; shot noise grows slower than 2x across the bins, so
            // capping at twice the global value keeps the ghost rejection on in such a bin.
            st.noise[b] = m < 0 ? all : std::clamp(m * 1.4826, 0.5, 2.0 * all);
        }
    }
    // Thresholds on the 4x block sum difference (quarter levels), per bin.
    int t0q[8], t1q[8];
    for (int b = 0; b < 8; ++b) {
        t0q[b] = static_cast<int>(std::lround(4 * (1.5 * st.noise[b] + 1.0)));
        t1q[b] = static_cast<int>(std::lround(4 * (4.0 * st.noise[b] + 2.0)));
        if (t1q[b] <= t0q[b]) t1q[b] = t0q[b] + 1;
    }

    // 5. Merge: the accelerator, else by rows of tiles across the threads.
    if (accelerator != nullptr) {
        std::vector<std::vector<Offset>> offsets(n);
        for (int i = 0; i < n; ++i) offsets[i] = align[i].tiles;
        std::vector<uint64_t> weights;
        if (accelerator->mergeBlocks(src, ref, kTile, offsets, t0q, t1q, out, weights) &&
            weights.size() == static_cast<size_t>(n)) {
            const double blocks = static_cast<double>(W / 2) * (H / 2);
            for (int i = 0; i < n; ++i) st.meanWeight[i] = i == ref ? 1.0 : static_cast<double>(weights[i]) / 256.0 / blocks;
            st.acceleratedMerge = true;
            st.milliseconds =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            return true;
        }
    }
    std::vector<double> weightSum(static_cast<size_t>(n) * threads, 0.0);
    std::vector<uint64_t> blockCount(threads, 0);
    auto work = [&](int part) {
        uint64_t blocks = 0;
        double* wsum = weightSum.data() + static_cast<size_t>(part) * n;
        for (int ty = part; ty < tilesY; ty += threads) {
            for (int tx = 0; tx < tilesX; ++tx) {
                int x0 = tx * kTile, y0 = ty * kTile;
                int x1 = std::min(W, x0 + kTile), y1 = std::min(H, y0 + kTile);
                const uint8_t* fy[kMaxFrames];
                const uint8_t* fuv[kMaxFrames];
                int fys[kMaxFrames], fuvs[kMaxFrames];
                for (int i = 0; i < n; ++i) {
                    Offset o = align[i].tiles[static_cast<size_t>(ty) * tilesX + tx];
                    // Chroma moves by half the luma offset (rounded down to the 2x2 grid).
                    int cdx = o.dx >> 1, cdy = o.dy >> 1;
                    fys[i] = src[i].stride;
                    fuvs[i] = src[i].uvStride;
                    fy[i] = src[i].y + static_cast<ptrdiff_t>(o.dy) * fys[i] + o.dx;
                    fuv[i] = src[i].uv + static_cast<ptrdiff_t>(cdy) * fuvs[i] + 2 * cdx;
                }
                for (int y = y0; y < y1; y += 2) {
                    const uint8_t* r0 = R.y + static_cast<size_t>(y) * R.stride;
                    const uint8_t* r1 = r0 + R.stride;
                    const uint8_t* ruv = R.uv + static_cast<size_t>(y / 2) * R.uvStride;
                    uint8_t* o0 = out.y + static_cast<size_t>(y) * out.stride;
                    uint8_t* o1 = o0 + out.stride;
                    uint8_t* ouv = out.uv + static_cast<size_t>(y / 2) * out.uvStride;
                    for (int x = x0; x < x1; x += 2) {
                        int ra = r0[x], rb = r0[x + 1], rc = r1[x], rd = r1[x + 1];
                        int rs = ra + rb + rc + rd;
                        int bin = std::min(7, rs >> 7);
                        int t0 = t0q[bin], t1 = t1q[bin];
                        // Accumulators in Q8 weights: the reference has weight 256.
                        uint32_t aa = 256u * ra, ab = 256u * rb, ac = 256u * rc, ad = 256u * rd;
                        uint32_t au = 256u * ruv[x], av = 256u * ruv[x + 1];
                        uint32_t wt = 256;
                        for (int i = 0; i < n; ++i) {
                            if (i == ref) continue;
                            const uint8_t* q0 = fy[i] + static_cast<size_t>(y) * fys[i] + x;
                            const uint8_t* q1 = q0 + fys[i];
                            int fa = q0[0], fb = q0[1], fc = q1[0], fd = q1[1];
                            int d = std::abs(rs - (fa + fb + fc + fd));
                            if (d >= t1) continue;
                            uint32_t w = d <= t0 ? 256u : static_cast<uint32_t>((256 * (t1 - d)) / (t1 - t0));
                            const uint8_t* quv = fuv[i] + static_cast<size_t>(y / 2) * fuvs[i] + x;
                            aa += w * fa;
                            ab += w * fb;
                            ac += w * fc;
                            ad += w * fd;
                            au += w * quv[0];
                            av += w * quv[1];
                            wt += w;
                            wsum[i] += w / 256.0;
                        }
                        uint32_t half = wt / 2;
                        o0[x] = static_cast<uint8_t>((aa + half) / wt);
                        o0[x + 1] = static_cast<uint8_t>((ab + half) / wt);
                        o1[x] = static_cast<uint8_t>((ac + half) / wt);
                        o1[x + 1] = static_cast<uint8_t>((ad + half) / wt);
                        ouv[x] = static_cast<uint8_t>((au + half) / wt);
                        ouv[x + 1] = static_cast<uint8_t>((av + half) / wt);
                        ++blocks;
                    }
                }
            }
        }
        blockCount[part] = blocks;
    };
    {
        std::vector<std::thread> pool;
        for (int p = 0; p < threads; ++p) pool.emplace_back(work, p);
        for (auto& t : pool) t.join();
    }
    uint64_t blocks = 0;
    for (uint64_t b : blockCount) blocks += b;
    for (int i = 0; i < n; ++i) {
        double s = 0;
        for (int p = 0; p < threads; ++p) s += weightSum[static_cast<size_t>(p) * n + i];
        st.meanWeight[i] = i == ref ? 1.0 : (blocks ? s / static_cast<double>(blocks) : 0.0);
    }
    st.milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    return true;
}

}  // namespace hyos::mfnr

namespace hyos::mfnr {

// Mean luma ratios past this (about 1.5x in linear light through the ISP's tone) are another exposure.
constexpr double kExposureTolerance = 1.2;

// Mean luma of a frame on every 8th row and column.
static double meanLevel(const Image& f) {
    uint64_t sum = 0, count = 0;
    for (int y = 0; y < f.height; y += 8) {
        const uint8_t* row = f.y + static_cast<size_t>(y) * f.stride;
        for (int x = 0; x < f.width; x += 8) sum += row[x];
        count += (f.width + 7) / 8;
    }
    return count ? static_cast<double>(sum) / count : 0.0;
}

// 0. Exposure: a frame whose mean luma is off the burst's median frame by more than
// kExposureTolerance is left out before the rest. The night photo burst goes to the Samsung HAL
// with a long manual exposure (src/session.cpp, "nightexp ... yuv"), and the sensor applies it a
// few frames late: the first frames keep the preview's short exposure, are the sharpest, and as
// the reference they would push every long frame out of the merge (rawmerge.cpp has the same
// filter for the RAW burst, 09/12/2026).
bool merge(const std::vector<Image>& frames, const Image& out, Stats* stats, int threads, Accelerator* accelerator,
           Warper* warper) {
    const int n = static_cast<int>(std::min<size_t>(frames.size(), kMaxFrames));
    if (n < 3) return mergeAll(frames, out, stats, threads, accelerator, warper);
    double level[kMaxFrames] = {};
    for (int i = 0; i < n; ++i) {
        if (!frames[i].y || frames[i].width < 8 || frames[i].height < 8) return mergeAll(frames, out, stats, threads, accelerator, warper);
        level[i] = meanLevel(frames[i]);
    }
    std::vector<double> sorted(level, level + n);
    std::sort(sorted.begin(), sorted.end());
    const double median = std::max(1.0, sorted[n / 2]);
    std::vector<Image> kept;
    std::vector<int> index;
    for (int i = 0; i < n; ++i) {
        const double ratio = std::max(1.0, level[i]) / median;
        if (ratio <= kExposureTolerance && ratio >= 1.0 / kExposureTolerance) {
            kept.push_back(frames[i]);
            index.push_back(i);
        }
    }
    Stats local;
    Stats& st = stats ? *stats : local;
    if (static_cast<int>(kept.size()) == n || kept.empty()) {
        const bool ok = mergeAll(frames, out, &st, threads, accelerator, warper);
        for (int i = 0; i < n; ++i) st.level[i] = level[i];
        return ok;
    }
    Stats sub;
    const bool ok = mergeAll(kept, out, &sub, threads, accelerator, warper);
    st = sub;
    st.frames = n;
    st.leftOut = n - static_cast<int>(kept.size());
    st.reference = index[sub.reference];
    for (int i = 0; i < kMaxFrames; ++i) {
        st.sharpness[i] = st.meanWeight[i] = 0;
        st.globalDx[i] = st.globalDy[i] = 0;
    }
    for (size_t k = 0; k < kept.size(); ++k) {
        const int i = index[k];
        st.sharpness[i] = sub.sharpness[k];
        st.meanWeight[i] = sub.meanWeight[k];
        st.globalDx[i] = sub.globalDx[k];
        st.globalDy[i] = sub.globalDy[k];
    }
    for (int i = 0; i < n; ++i) st.level[i] = level[i];
    return ok;
}

}  // namespace hyos::mfnr
