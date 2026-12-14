// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: host test of the hwproc RAW16 super resolution (plugins/hwproc/rawsr.cpp). A synthetic
// scene with detail up to the sensor's sampling limit (a zone plate, fine bars and hard colour
// edges) is rendered into a GRBG burst (10 bits, black 64, white balance gains) with known
// sub-pixel shifts, as hand tremor would; the 2x crop must come closer to the ideal 2x image than the
// reference frame alone resampled, recover the shifts, leave a moving object to the reference and a
// frame of another exposure out, and keep a grey neutral.
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

#include "../plugins/hwproc/rawsr.h"

using namespace hyos::rawsr;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

constexpr int W = 1024, H = 768, kBlack = 64, kWhite = 1023;
constexpr int kCfa = 1;  // GRBG
const float kGains[4] = {1.9f, 1.0f, 1.0f, 1.5f};

int colourOf(int x, int y) {
    static const int k[4] = {1, 0, 2, 1};  // GRBG: G R / B G
    return k[((y & 1) << 1) | (x & 1)];
}
int channelOf(int x, int y) {
    static const int k[4] = {1, 0, 3, 2};
    return k[((y & 1) << 1) | (x & 1)];
}

// The scene in balanced linear light (0..1), colour 0 red, 1 green, 2 blue, at continuous pixel
// coordinates.
float scene(int colour, double x, double y, bool movingSquare = false) {
    double l;
    const double cx = 520, cy = 380;
    const double r2 = (x - cx) * (x - cx) + (y - cy) * (y - cy);
    if (x < 400 && y < 300)
        l = 0.25 + 0.2 * std::sin(r2 * 0.0018);  // zone plate corner (rises past the sampling limit)
    else if (x > 640 && y < 380)
        l = (static_cast<int>(std::floor(x / 2.6)) % 2) ? 0.45 : 0.1;  // fine vertical bars
    else
        l = 0.3 + 0.15 * std::sin(r2 * 0.0011) * std::cos(x * 0.05);
    double c[3] = {l, l, l};
    // Hard colour edges: a red disc and a blue band.
    if ((x - 560) * (x - 560) + (y - 520) * (y - 520) < 60 * 60) c[0] = 0.6, c[1] = 0.12, c[2] = 0.08;
    if (y > 600 && y < 640 && x > 300) c[0] = 0.05, c[1] = 0.1, c[2] = 0.55;
    if (movingSquare && x > 420 && x < 470 && y > 330 && y < 380) c[0] = c[1] = c[2] = 0.9;
    return static_cast<float>(c[colour]);
}

// The scene over one pixel square centred at (x, y) (3x3 points).
float pixel(int colour, double x, double y, bool movingSquare = false) {
    float s = 0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) s += scene(colour, x + i / 3.0, y + j / 3.0, movingSquare);
    return s / 9;
}

// One frame of the scene seen from offset (sx, sy): frame(p) = scene(p + s). Noise in DN.
std::vector<uint16_t> render(double sx, double sy, double noise, double exposure, bool movingSquare, std::mt19937& rng) {
    std::vector<uint16_t> f(static_cast<size_t>(W) * H);
    std::normal_distribution<double> gauss(0.0, 1.0);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int c = channelOf(x, y);
            const double v = exposure * pixel(colourOf(x, y), x + 0.5 + sx, y + 0.5 + sy, movingSquare) / kGains[c];
            double dn = kBlack + v * (kWhite - kBlack);
            if (noise > 0) dn += gauss(rng) * std::sqrt(noise * noise + 0.3 * (dn - kBlack));
            f[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(std::clamp<long>(std::lround(dn), 0, kWhite));
        }
    return f;
}

// RMS error of an output mosaic against the ideal one (each output pixel: the scene over a sensor
// pixel square at its place in the reference frame), over the output without a border, optionally
// only inside / outside a rectangle of reference pixels.
double rmsError(const std::vector<uint16_t>& out, const Rect& crop, double refSx, double refSy, int border,
                int region = 0, double rx0 = 0, double ry0 = 0, double rx1 = 0, double ry1 = 0) {
    const double step = static_cast<double>(crop.width) / W;
    double se = 0;
    long n = 0;
    for (int y = border; y < H - border; ++y)
        for (int x = border; x < W - border; ++x) {
            const double px = crop.x + (x + 0.5) * step, py = crop.y + (y + 0.5) * step;
            const bool inside = px >= rx0 && px < rx1 && py >= ry0 && py < ry1;
            if ((region > 0 && !inside) || (region < 0 && inside)) continue;
            const double ideal = pixel(colourOf(x, y), px + refSx, py + refSy);
            const double d = out[static_cast<size_t>(y) * W + x] / 16383.0 - ideal;
            se += d * d;
            ++n;
        }
    return std::sqrt(se / std::max(1L, n));
}

Balance balance() {
    Balance b;
    b.cfa = kCfa;
    for (int c = 0; c < 4; ++c) b.black[c] = kBlack, b.gains[c] = kGains[c];
    b.white = kWhite;
    return b;
}

void synthetic() {
    std::mt19937 rng(990);
    std::uniform_real_distribution<double> shift(-3.0, 3.0);
    const int n = 8;
    std::vector<double> sx(n), sy(n);
    std::vector<std::vector<uint16_t>> clean(n), noisy(n);
    for (int i = 0; i < n; ++i) {
        sx[i] = i == 0 ? 0 : shift(rng);
        sy[i] = i == 0 ? 0 : shift(rng);
        clean[i] = render(sx[i], sy[i], 0, 1.0, false, rng);
        noisy[i] = render(sx[i], sy[i], 2.0, 1.0, false, rng);
    }
    const Rect crop{256, 192, 512, 384};  // 2x
    std::vector<uint16_t> out(static_cast<size_t>(W) * H);
    const Output o{out.data(), W, H, W, 16383.0f};
    auto frames = [&](const std::vector<std::vector<uint16_t>>& set, int count) {
        std::vector<Raw> v;
        for (int i = 0; i < count; ++i) v.push_back({set[i].data(), W, H, W});
        return v;
    };

    // Detail: noise-free frames, single against the burst.
    Stats one, all;
    check(superResolve(frames(clean, 1), balance(), crop, o, &one, 8), "single frame resampled");
    const double e1 = rmsError(out, crop, sx[0], sy[0], 16);
    check(superResolve(frames(clean, n), balance(), crop, o, &all, 8), "8-frame super resolution");
    const double e8 = rmsError(out, crop, sx[all.reference], sy[all.reference], 16);
    std::printf("  ideal 2x error: single %.4f, 8 frames %.4f (align %.0f ms, merge %.0f ms), reference %d\n", e1, e8,
                all.alignMilliseconds, all.mergeMilliseconds, all.reference);
    double bars[2];
    for (int count : {1, n}) {
        Stats s;
        superResolve(frames(clean, count), balance(), crop, o, &s, 8);
        const double rx = sx[s.reference], ry = sy[s.reference];
        bars[count == n] = rmsError(out, crop, rx, ry, 16, 1, 650, 0, 2000, 370);
        std::printf("  %d frame(s) by region: bars %.4f, red disc %.4f, smooth %.4f (%d phases)\n", count, bars[count == n],
                    rmsError(out, crop, rx, ry, 16, 1, 490, 450, 630, 590),
                    rmsError(out, crop, rx, ry, 16, 1, 300, 250, 480, 440), s.phases);
    }
    // The bars and edges hold detail beyond what any sampling resolves; what is left of the error
    // there is that part.
    check(e8 < 0.85 * e1 && bars[1] < 0.85 * bars[0], "8 frames resolve detail a single frame cannot (error below 0.85)");

    // Tripod: 8 copies of the reference (no new sample positions) do no worse than it alone.
    std::vector<std::vector<uint16_t>> still(n, clean[0]);
    Stats tripod;
    superResolve(frames(still, n), balance(), crop, o, &tripod, 8);
    const double et = rmsError(out, crop, sx[0], sy[0], 16);
    std::printf("  tripod: 8 identical frames %.4f (single %.4f), %d phase(s)\n", et, e1, tripod.phases);
    check(tripod.phases == 1 && et <= 1.02 * e1, "tripod burst: no worse than the single frame");

    double worst = 0;
    for (int i = 0; i < n; ++i) {
        const double ex = sx[all.reference] - sx[i], ey = sy[all.reference] - sy[i];
        worst = std::max(worst, std::max(std::abs(all.shiftX[i] - ex), std::abs(all.shiftY[i] - ey)));
        std::printf("  frame %d: shift %+.2f,%+.2f (true %+.2f,%+.2f), weight %.2f, sharpness %.1f\n", i, all.shiftX[i],
                    all.shiftY[i], ex, ey, all.meanWeight[i], all.sharpness[i]);
    }
    check(worst < 0.15, "shifts recovered within 0.15 pixel");

    // Detail with noise: the noisy burst against the noisy single frame.
    Stats nOne, nAll;
    superResolve(frames(noisy, 1), balance(), crop, o, &nOne, 8);
    const double n1 = rmsError(out, crop, sx[0], sy[0], 16);
    superResolve(frames(noisy, n), balance(), crop, o, &nAll, 8);
    const double n8 = rmsError(out, crop, sx[nAll.reference], sy[nAll.reference], 16);
    std::printf("  noisy ideal 2x error: single %.4f, 8 frames %.4f, guide noise %.2f\n", n1, n8, nAll.noise);
    check(n8 < 0.85 * n1, "noisy burst: error below 0.85 of the single frame");

    // Noise alone: a flat grey at a low level with shot and read noise, shifted frames.
    {
        std::normal_distribution<double> gauss(0.0, 1.0);
        std::vector<std::vector<uint16_t>> grey(n, std::vector<uint16_t>(static_cast<size_t>(W) * H));
        for (auto& f : grey)
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    const double dn = kBlack + 0.15 / kGains[channelOf(x, y)] * (kWhite - kBlack);
                    f[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(
                            std::clamp<long>(std::lround(dn + gauss(rng) * std::sqrt(4.0 + 0.3 * (dn - kBlack))), 0, kWhite));
                }
        auto spread = [&](int count) {
            superResolve(frames(grey, count), balance(), crop, o, nullptr, 8);
            double s = 0, s2 = 0;
            long k = 0;
            for (int y = 16; y < H - 16; y += 2)
                for (int x = 17; x < W - 16; x += 2) {  // one green site per quad
                    const double v = out[static_cast<size_t>(y) * W + x] / 16383.0;
                    s += v;
                    s2 += v * v;
                    ++k;
                }
            return std::sqrt(std::max(0.0, s2 / k - (s / k) * (s / k)));
        };
        const double s1 = spread(1), s8 = spread(n);
        std::printf("  flat noise (green): single %.4f, 8 frames %.4f (ratio %.2f)\n", s1, s8, s8 / s1);
        check(s8 < 0.6 * s1, "noise of a flat grey below 0.6 of the single frame");
    }

    // Robustness: frame 3 sees a bright square the others do not; the result keeps the
    // reference's view there (frame 0 forced as reference by leaving only it sharp is not needed:
    // compare against the reference's own scene).
    std::vector<std::vector<uint16_t>> moving = clean;
    moving[3] = render(sx[3], sy[3], 0, 1.0, true, rng);
    Stats mv;
    superResolve(frames(moving, n), balance(), crop, o, &mv, 8);
    const int r = mv.reference;
    const double inSquare = rmsError(out, crop, sx[r], sy[r], 16, 1, 425 - sx[r], 335 - sy[r], 465 - sx[r], 375 - sy[r]);
    std::printf("  moving square: error inside %.4f (reference %d, frame 3 weight %.2f)\n", inSquare, r,
                mv.meanWeight[3]);
    check(r != 3 && inSquare < 0.04, "moving square not ghosted in (error inside below 0.04)");

    // Exposure: a frame at half the level is left out.
    std::vector<std::vector<uint16_t>> mixed = clean;
    mixed[5] = render(sx[5], sy[5], 0, 0.5, false, rng);
    Stats mx;
    superResolve(frames(mixed, n), balance(), crop, o, &mx, 8);
    check(mx.used == n - 1 && mx.meanWeight[5] == 0, "a frame at half the exposure left out");

    // Neutral: a flat grey with the white balance gains comes out equal in every channel.
    std::vector<uint16_t> flat(static_cast<size_t>(W) * H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
            flat[static_cast<size_t>(y) * W + x] =
                    static_cast<uint16_t>(std::lround(kBlack + 0.4 / kGains[channelOf(x, y)] * (kWhite - kBlack)));
    std::vector<Raw> flats(4, Raw{flat.data(), W, H, W});
    superResolve(flats, balance(), crop, o, nullptr, 8);
    double lo = 1, hi = 0;
    for (int y = 8; y < H - 8; ++y)
        for (int x = 8; x < W - 8; ++x) {
            const double v = out[static_cast<size_t>(y) * W + x] / 16383.0;
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
    std::printf("  flat grey 0.4: output %.4f..%.4f\n", lo, hi);
    check(lo > 0.395 && hi < 0.405, "a balanced grey stays neutral");

    // Refusals.
    std::vector<Raw> bad = frames(clean, 2);
    bad[1].width = W / 2;
    check(!superResolve(bad, balance(), crop, o, nullptr, 8), "frames of another size refused");
    check(!superResolve(frames(clean, 2), balance(), crop, Output{out.data(), W - 1, H, W, 16383.0f}, nullptr, 8),
          "odd output width refused");
}

}  // namespace

int main() {
    synthetic();
    std::printf("%s\n", failures ? "rawsr test FAILED" : "rawsr test passed");
    return failures ? 1 : 0;
}
