// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: host test of the hwproc RAW16 burst merge (plugins/hwproc/rawmerge.cpp). A dark
// synthetic GRBG scene (10 bits, black 64) is cut at known even offsets into a noisy burst with one
// blurred frame and one frame with a bright moving square; the merge must pick a sharp reference,
// find the offsets, lower the noise and not ghost the square. With RAW16 dumps from the device
// (hwproc/<stamp>_rawin<i>_<w>x<h>.raw16) as arguments, it merges them and writes
// <dir>/rawmerged_<w>x<h>.raw16 with the statistics.
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "../plugins/hwproc/rawmerge.h"

using hyos::rawmerge::Raw;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int kBlack = 64, kWhite = 1023;

// Noise of a merged or single frame against the clean scene, per sample, away from the borders and
// outside an excluded rectangle.
double rmsError(const uint16_t* a, int as, const std::vector<uint16_t>& clean, int cs, int W, int H, int margin,
                int ex0 = 0, int ey0 = 0, int ex1 = 0, int ey1 = 0) {
    double se = 0;
    long n = 0;
    for (int y = margin; y < H - margin; ++y)
        for (int x = margin; x < W - margin; ++x) {
            if (x >= ex0 && x < ex1 && y >= ey0 && y < ey1) continue;
            double d = static_cast<double>(a[static_cast<size_t>(y) * as + x]) - clean[static_cast<size_t>(y) * cs + x];
            se += d * d;
            ++n;
        }
    return std::sqrt(se / n);
}

void synthetic() {
    const int W = 1024, H = 768, M = 64, CW = W + 2 * M, CH = H + 2 * M;
    // Scene in linear light above black, per colour: gradients, texture and hard edges, dark.
    std::vector<float> scene(static_cast<size_t>(CW) * CH * 3);
    for (int y = 0; y < CH; ++y)
        for (int x = 0; x < CW; ++x) {
            double v = 40 + 25 * std::sin(x * 0.09) * std::cos(y * 0.06) + 0.03 * x;
            if (((x / 41) + (y / 31)) % 2) v += 30;
            float* p = &scene[(static_cast<size_t>(y) * CW + x) * 3];
            p[0] = static_cast<float>(v * 0.8);
            p[1] = static_cast<float>(v);
            p[2] = static_cast<float>(v * 0.6);
        }
    // Non-periodic content: random rectangles, so the alignment has one right answer.
    {
        std::mt19937 shapes(3);
        for (int k = 0; k < 90; ++k) {
            int rx = static_cast<int>(shapes() % (CW - 60)), ry = static_cast<int>(shapes() % (CH - 60));
            int rw = 8 + static_cast<int>(shapes() % 50), rh = 8 + static_cast<int>(shapes() % 50);
            float level = static_cast<float>(10 + shapes() % 90);
            for (int y = ry; y < ry + rh; ++y)
                for (int x = rx; x < rx + rw; ++x)
                    for (int c = 0; c < 3; ++c) scene[(static_cast<size_t>(y) * CW + x) * 3 + c] = level * (c == 1 ? 1.0f : 0.7f);
        }
    }
    // GRBG: G R / B G.
    auto colourAt = [](int x, int y) { return (y & 1) == 0 ? ((x & 1) == 0 ? 1 : 0) : ((x & 1) == 0 ? 2 : 1); };
    const int n = 6;
    const int offX[n] = {0, 6, -4, 10, -8, 2}, offY[n] = {0, -2, 4, 6, -6, 8};
    const int blurred = 3, moving = 4;
    std::mt19937 rng(11);
    std::vector<std::vector<uint16_t>> frames(n);
    const int stride = W + 32;
    std::vector<uint16_t> clean(static_cast<size_t>(W) * H);  // the scene as frame 0 sees it, no noise
    for (int i = 0; i < n; ++i) {
        frames[i].assign(static_cast<size_t>(stride) * H, 0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int sx = x + M + offX[i], sy = y + M + offY[i];
                int c = colourAt(x, y);
                double v;
                if (i == blurred) {
                    // A 5x5 box over the same colour (steps of 2).
                    double s = 0;
                    for (int k = -2; k <= 2; ++k)
                        for (int j = -2; j <= 2; ++j)
                            s += scene[(static_cast<size_t>(sy + 2 * k) * CW + sx + 2 * j) * 3 + c];
                    v = s / 25;
                } else {
                    v = scene[(static_cast<size_t>(sy) * CW + sx) * 3 + c];
                }
                if (i == moving && x >= 400 && x < 520 && y >= 300 && y < 420) v = 600;
                if (i == 0) clean[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(std::lround(v + kBlack));
                // Shot noise (gain 0.5 DN per electron) and read noise of 3 DN.
                double sigma = std::sqrt(std::max(0.0, v) * 0.5 + 9.0);
                std::normal_distribution<double> noise(0.0, sigma);
                double s = std::clamp(v + kBlack + noise(rng), 0.0, static_cast<double>(kWhite));
                frames[i][static_cast<size_t>(y) * stride + x] = static_cast<uint16_t>(std::lround(s));
            }
    }
    std::vector<Raw> raws;
    for (int i = 0; i < n; ++i) raws.push_back({frames[i].data(), W, H, stride});
    std::vector<uint16_t> out(static_cast<size_t>(W) * H, 0);
    hyos::rawmerge::Stats st;
    bool ok = hyos::rawmerge::merge(raws, out.data(), W, kBlack, kWhite, &st, 4);
    check(ok, "merge accepted the burst");
    if (!ok) return;
    std::printf("   %d frames in %.0f ms, reference %d\n", st.frames, st.milliseconds, st.reference);
    for (int i = 0; i < n; ++i)
        std::printf("   frame %d: sharpness %.2f offset %+d,%+d weight %.2f\n", i, st.sharpness[i], st.globalDx[i],
                    st.globalDy[i], st.meanWeight[i]);
    std::printf("   noise per bin:");
    for (double v : st.noise) std::printf(" %.1f", v);
    std::printf("\n");
    check(st.reference != blurred, "the blurred frame is not the reference");
    // The merge is relative to the reference; the test scene is relative to frame 0.
    const int rdx = offX[st.reference], rdy = offY[st.reference];
    bool offsets = true;
    for (int i = 0; i < n; ++i) {
        if (i == st.reference) continue;
        offsets = offsets && std::abs(st.globalDx[i] - (rdx - offX[i])) <= 2 && std::abs(st.globalDy[i] - (rdy - offY[i])) <= 2;
    }
    check(offsets, "global offsets found within one quad");
    // The clean scene as the reference sees it.
    std::vector<uint16_t> refClean(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int sx = x + M + rdx, sy = y + M + rdy;
            refClean[static_cast<size_t>(y) * W + x] =
                    static_cast<uint16_t>(std::lround(scene[(static_cast<size_t>(sy) * CW + sx) * 3 + colourAt(x, y)] + kBlack));
        }
    // The square of the moving frame, in reference coordinates, with a margin.
    int ex0 = 400 + offX[moving] - rdx - 24, ey0 = 300 + offY[moving] - rdy - 24;
    int ex1 = ex0 + 120 + 48, ey1 = ey0 + 120 + 48;
    double single = rmsError(frames[st.reference].data(), stride, refClean, W, W, H, 32, ex0, ey0, ex1, ey1);
    double merged = rmsError(out.data(), W, refClean, W, W, H, 32, ex0, ey0, ex1, ey1);
    std::printf("   rms error: reference %.2f, merged %.2f (%.2fx)\n", single, merged, single / merged);
    check(merged < single / 1.6, "noise lowered at least 1.6x");
    // No ghost: inside the square the merged frame stays at the scene level (the square is 600 DN).
    double inside = 0;
    long cnt = 0;
    for (int y = ey0 + 30; y < ey1 - 30; ++y)
        for (int x = ex0 + 30; x < ex1 - 30; ++x) {
            inside += std::abs(static_cast<double>(out[static_cast<size_t>(y) * W + x]) - refClean[static_cast<size_t>(y) * W + x]);
            ++cnt;
        }
    inside /= cnt;
    std::printf("   mean error inside the moving square: %.2f DN\n", inside);
    check(inside < 3 * single, "no ghost of the moving square");
    // Colour filter phase kept: the mean of each CFA site matches the reference's.
    double site[4] = {}, siteRef[4] = {};
    for (int y = 64; y < H - 64; ++y)
        for (int x = 64; x < W - 64; ++x) {
            int s = ((y & 1) << 1) | (x & 1);
            site[s] += out[static_cast<size_t>(y) * W + x];
            siteRef[s] += refClean[static_cast<size_t>(y) * W + x];
        }
    bool phase = true;
    for (int s = 0; s < 4; ++s) phase = phase && std::abs(site[s] - siteRef[s]) / siteRef[s] < 0.02;
    check(phase, "colour filter phase kept");

    // A frame at another exposure (as when the first burst frame was taken before the manual night
    // exposure took effect): 0.4x the level, no blur, so it is the sharpest on a common guide. It
    // must be left out instead of becoming the reference the others fail to align to.
    std::vector<uint16_t> dark(static_cast<size_t>(stride) * H, 0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int c = colourAt(x, y);
            double v = 0.4 * scene[(static_cast<size_t>(y + M) * CW + x + M) * 3 + c];
            std::normal_distribution<double> noise(0.0, std::sqrt(v * 0.5 + 9.0));
            double s = std::clamp(v + kBlack + noise(rng), 0.0, static_cast<double>(kWhite));
            dark[static_cast<size_t>(y) * stride + x] = static_cast<uint16_t>(std::lround(s));
        }
    std::vector<Raw> mixed = {{dark.data(), W, H, stride}};
    mixed.insert(mixed.end(), raws.begin(), raws.end());
    hyos::rawmerge::Stats sm;
    ok = hyos::rawmerge::merge(mixed, out.data(), W, kBlack, kWhite, &sm, 4);
    check(ok, "merge accepted the mixed-exposure burst");
    if (!ok) return;
    std::printf("   mixed burst: %d dropped, reference %d, frame 0 level %.2f weight %.2f\n", sm.dropped, sm.reference,
                sm.brightness[0], sm.meanWeight[0]);
    check(sm.dropped == 1 && sm.meanWeight[0] == 0.0, "the frame at another exposure is left out");
    check(sm.reference != 0 && sm.reference != blurred + 1, "the reference is a sharp frame at the burst exposure");
}

// Too small and mismatched bursts are refused without touching the output.
void refusals() {
    std::vector<uint16_t> a(64 * 64, 100), b(128 * 128, 100), out(128 * 128, 7);
    hyos::rawmerge::Stats st;
    check(!hyos::rawmerge::merge({{a.data(), 64, 64, 64}}, out.data(), 128, 64, 1023, &st, 2), "tiny frame refused");
    check(!hyos::rawmerge::merge({{b.data(), 128, 128, 128}, {a.data(), 64, 64, 64}}, out.data(), 128, 64, 1023, &st, 2),
          "mismatched sizes refused");
    check(out[0] == 7, "output untouched on refusal");
}

// Device dumps: <dir>/<stamp>_rawin<i>_<w>x<h>.raw16, merged into <dir>/rawmerged_<w>x<h>.raw16.
int dumps(int argc, char** argv) {
    std::vector<std::vector<uint16_t>> data;
    std::vector<Raw> raws;
    int W = 0, H = 0;
    std::string dir;
    for (int i = 1; i < argc; ++i) {
        std::string path = argv[i];
        int w = 0, h = 0;
        size_t us = path.rfind('_');
        if (us == std::string::npos || std::sscanf(path.c_str() + us + 1, "%dx%d", &w, &h) != 2 || w < 2 || h < 2) {
            std::fprintf(stderr, "%s: no <w>x<h> in the name\n", path.c_str());
            return 2;
        }
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) {
            std::perror(path.c_str());
            return 2;
        }
        data.emplace_back(static_cast<size_t>(w) * h);
        size_t got = std::fread(data.back().data(), 2, data.back().size(), f);
        std::fclose(f);
        if (got != data.back().size()) {
            std::fprintf(stderr, "%s: short file\n", path.c_str());
            return 2;
        }
        W = w, H = h;
        dir = path.substr(0, path.find_last_of('/') + 1);
    }
    for (auto& d : data) raws.push_back({d.data(), W, H, W});
    std::vector<uint16_t> out(static_cast<size_t>(W) * H);
    hyos::rawmerge::Stats st;
    const char* black = std::getenv("BLACK");
    const char* white = std::getenv("WHITE");
    if (!hyos::rawmerge::merge(raws, out.data(), W, black ? std::atof(black) : 64.0f, white ? std::atof(white) : 1023.0f,
                               &st, 8)) {
        std::fprintf(stderr, "merge refused\n");
        return 1;
    }
    std::printf("%d frames in %.0f ms, reference %d\n", st.frames, st.milliseconds, st.reference);
    for (int i = 0; i < st.frames; ++i)
        std::printf("frame %d: sharpness %.2f offset %+d,%+d weight %.2f\n", i, st.sharpness[i], st.globalDx[i],
                    st.globalDy[i], st.meanWeight[i]);
    char name[64];
    std::snprintf(name, sizeof name, "rawmerged_%dx%d.raw16", W, H);
    std::string path = dir + name;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f || std::fwrite(out.data(), 2, out.size(), f) != out.size()) {
        std::perror(path.c_str());
        return 1;
    }
    std::fclose(f);
    std::printf("wrote %s\n", path.c_str());
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) return dumps(argc, argv);
    synthetic();
    refusals();
    std::printf("%s\n", failures ? "rawmerge test FAILED" : "rawmerge test passed");
    return failures ? 1 : 0;
}
