// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: host test of the portrait depth-of-field rendering (plugins/bokeh/bokeh.cpp). A
// synthetic NV12 scene: a textured grey background at 10 m with small light sources, a dark red
// subject at 1 m (the focus), a textured object at 33 cm in front and a corner without depth; the
// depth map is coarse (a quarter of the frame size, as a ToF map). The subject must stay sharp and
// keep its edge, the background must blur by the expected circle without taking the subject's
// colour, a light source must spread into a disc of about the circle's radius, a smaller aperture
// must blur less, the pixels without depth must stay as they were, and grey must stay grey.
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../plugins/bokeh/bokeh.h"

using namespace hyos::bokeh;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int W = 1600, H = 1200, DW = 400, DH = 300;
constexpr int SX0 = 600, SX1 = 1000, SY0 = 300, SY1 = 1100;  // subject
constexpr int FX = 220, FY = 1000, FR = 130;                 // foreground disc
constexpr int NX0 = 1450, NY0 = 0;                           // corner without depth (to the edges)
const int kDots[][2] = {{200, 200}, {1250, 650}, {400, 650}};

bool inSubject(int x, int y) { return x >= SX0 && x < SX1 && y >= SY0 && y < SY1; }
bool inFore(int x, int y) { return (x - FX) * (x - FX) + (y - FY) * (y - FY) < FR * FR; }
bool inNoDepth(int x, int y) { return x >= NX0 && y < NY0 + 150; }

struct Frame {
    std::vector<uint8_t> y, uv;
    Yuv yuv() { return {y.data(), uv.data(), W, H, W, W, false}; }
};

Frame scene() {
    Frame f{std::vector<uint8_t>(W * H), std::vector<uint8_t>(W * H / 2)};
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int v;
            if (inFore(x, y)) v = ((x / 3 + y / 3) & 1) ? 200 : 110;
            else if (inSubject(x, y)) v = (x / 2) & 1 ? 75 : 45;
            else v = ((x / 2 + y / 2) & 1) ? 175 : 125;
            f.y[y * W + x] = static_cast<uint8_t>(v);
        }
    for (auto& d : kDots)
        for (int y = d[1] - 2; y <= d[1] + 2; ++y)
            for (int x = d[0] - 2; x <= d[0] + 2; ++x) f.y[y * W + x] = 255;
    for (int y = 0; y < H / 2; ++y)
        for (int x = 0; x < W; x += 2) {
            bool subj = inSubject(x, y * 2) && inSubject(x + 1, y * 2 + 1);
            f.uv[y * W + x] = subj ? 110 : 128;      // U
            f.uv[y * W + x + 1] = subj ? 170 : 128;  // V
        }
    return f;
}

std::vector<float> depthMap() {
    std::vector<float> d(DW * DH);
    for (int y = 0; y < DH; ++y)
        for (int x = 0; x < DW; ++x) {
            int px = x * W / DW + W / DW / 2, py = y * H / DH + H / DH / 2;
            float n = 0.1f;
            if (inSubject(px, py)) n = 1.0f;
            if (inFore(px, py)) n = 3.0f;
            if (inNoDepth(px, py)) n = 0;
            d[y * DW + x] = n;
        }
    return d;
}

double meanAbsDiff(const Frame& a, const Frame& b, bool (*region)(int, int), int inset) {
    double s = 0;
    long n = 0;
    for (int y = inset; y < H - inset; ++y)
        for (int x = inset; x < W - inset; ++x) {
            bool all = region(x, y) && region(x - inset, y) && region(x + inset, y) && region(x, y - inset) && region(x, y + inset);
            if (!all) continue;
            s += std::abs(a.y[y * W + x] - b.y[y * W + x]);
            ++n;
        }
    return n ? s / n : 1e9;
}

// Mean |Y(x) - Y(x+1)| over a rectangle.
double detail(const Frame& f, int x0, int y0, int x1, int y1) {
    double s = 0;
    long n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) s += std::abs(f.y[y * W + x] - f.y[y * W + x + 1]), ++n;
    return s / n;
}

double meanY(const Frame& f, int x0, int y0, int x1, int y1) {
    double s = 0;
    long n = 0;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) s += f.y[y * W + x], ++n;
    return s / n;
}

}  // namespace

int main() {
    Frame src = scene();
    std::vector<float> dm = depthMap();
    Depth depth{dm.data(), DW, DH, DW};
    Params p;
    p.fNumber = 2.0f;
    p.focusX = 0.5f, p.focusY = 0.55f;

    Frame out = src;
    Stats st;
    check(render(src.yuv(), depth, p, out.yuv(), &st), "render at f/2");
    const float expected = p.strength / p.fNumber * W * 0.9f;  // background circle radius
    std::printf("focus n %.3f, max radius %.1f px (background %.1f), scale %d, %.0f ms\n", st.focusInverseDepth,
                st.maxRadiusPixels, expected, st.scale, st.milliseconds);
    check(std::fabs(st.focusInverseDepth - 1.0f) < 1e-3f, "focus read on the subject");

    // The subject keeps its detail, up to a few pixels from its edge.
    double subj = meanAbsDiff(out, src, inSubject, 6);
    std::printf("subject change %.2f levels\n", subj);
    check(subj < 1.0, "subject unchanged");

    // The background loses its detail (far from everything).
    double before = detail(src, 1100, 800, 1500, 1150), after = detail(out, 1100, 800, 1500, 1150);
    std::printf("background detail %.2f -> %.2f\n", before, after);
    check(after < 0.12 * before, "background blurred");

    // No subject colour on the background next to it: the ring 12..40 px right of the subject
    // keeps the far background's level and stays grey.
    double far = meanY(out, 1100, 800, 1500, 1150), ring = meanY(out, SX1 + 12, 500, SX1 + 40, 900);
    std::printf("background mean %.1f, ring next to the subject %.1f\n", far, ring);
    check(std::fabs(ring - far) < 8, "no subject halo on the background");
    {
        double u = 0, v = 0;
        long n = 0;
        for (int y = 250; y < 450; ++y)
            for (int x = SX1 + 12; x < SX1 + 40; x += 2) u += out.uv[y * W + x], v += out.uv[y * W + x + 1], ++n;
        std::printf("ring chroma %.1f %.1f\n", u / n, v / n);
        check(std::fabs(u / n - 128) < 4 && std::fabs(v / n - 128) < 4, "ring stays grey");
    }
    // The subject's own edge: the column just inside keeps its level.
    double edgeIn = meanY(out, SX1 - 4, 500, SX1 - 1, 900), edgeSrc = meanY(src, SX1 - 4, 500, SX1 - 1, 900);
    std::printf("subject edge %.1f (source %.1f)\n", edgeIn, edgeSrc);
    check(std::fabs(edgeIn - edgeSrc) < 6, "subject edge kept");

    // A light source spreads into a disc of about the background circle.
    {
        const int dx = kDots[1][0], dy = kDots[1][1];
        double bg = meanY(out, dx + 60, dy - 20, dx + 100, dy + 20);
        int radius = 0;
        for (int r = 0; r < 80; ++r)
            if (out.y[dy * W + dx + r] > bg + 3) radius = r;
        std::printf("light source disc radius %d px (expected about %.0f), background %.1f, centre %d\n", radius, expected, bg,
                    out.y[dy * W + dx]);
        check(radius > 0.6 * expected && radius < 1.35 * expected, "light source disc radius");
    }

    // The foreground blurs too.
    double fb = detail(src, FX - 60, FY - 60, FX + 60, FY + 60), fa = detail(out, FX - 60, FY - 60, FX + 60, FY + 60);
    std::printf("foreground detail %.2f -> %.2f\n", fb, fa);
    check(fa < 0.25 * fb, "foreground blurred");

    // Without depth: kept.
    double nd = meanAbsDiff(out, src, inNoDepth, 40);
    std::printf("no-depth corner change %.2f\n", nd);
    check(nd < 1.0, "pixels without depth kept");

    // A smaller aperture blurs less.
    Frame out8 = src;
    Params p8 = p;
    p8.fNumber = 8.0f;
    check(render(src.yuv(), depth, p8, out8.yuv(), &st), "render at f/8");
    double after8 = detail(out8, 1100, 800, 1500, 1150);
    std::printf("background detail at f/8 %.2f\n", after8);
    check(after8 > after * 1.5 && after8 < before, "f/8 blurs less than f/2");

    // In place gives the same frame.
    Frame inplace = src;
    check(render(inplace.yuv(), depth, p, inplace.yuv(), nullptr), "render in place");
    check(inplace.y == out.y && inplace.uv == out.uv, "in place equals out of place");

    // Refusals.
    Params bad = p;
    bad.focusX = 0.95f, bad.focusY = 0.02f;  // focus on the corner without depth
    check(!render(src.yuv(), depth, bad, out.yuv(), nullptr), "no depth at the focus point refused");
    bad.focusInverseDepth = 1.0f;
    check(render(src.yuv(), depth, bad, out.yuv(), nullptr), "explicit focus accepted");

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
