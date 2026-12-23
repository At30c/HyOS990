// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: host test of the YUV HDR tone (plugins/hwproc/yuvtone.h). A linear scene with a dark room,
// a bright window and a red patch is encoded as the ISP's YUV (sRGB curve, full-range BT.601) once at
// its normal exposure and once 1.6 EV under it, as the HDR burst takes it; the tone then gives the
// underexposed frame its light back. Checks: the dark room comes back to its normal level, the
// window keeps its texture where the normal exposure clipped it, the red keeps its hue, and a gain
// of 1 is refused. By At30c, GPL-3.0-or-later.
#include "../plugins/hwproc/yuvtone.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

float toGamma(float v) {
    v = std::clamp(v, 0.0f, 1.0f);
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

constexpr int W = 1024, H = 768;

struct Yuv {
    std::vector<uint8_t> y, uv;
    hyos::yuvtone::Frame frame() {
        hyos::yuvtone::Frame f;
        f.y = y.data();
        f.uv = uv.data();
        f.width = W;
        f.height = H;
        f.stride = W;
        f.uvStride = W;
        return f;
    }
};

// The scene's linear RGB at (x, y).
void scene(int x, int y, float* rgb) {
    const float texture = 1.0f + 0.2f * std::sin(x * 0.21f) * std::cos(y * 0.17f);
    float l = x < W / 2 ? 0.04f : 1.6f;  // the room, the window (blown out at the normal exposure)
    rgb[0] = rgb[1] = rgb[2] = l * texture;
    if (x >= 100 && x < 300 && y >= 300 && y < 500) {  // a red patch in the room
        rgb[0] = 0.10f * texture;
        rgb[1] = 0.02f * texture;
        rgb[2] = 0.02f * texture;
    }
}

// The scene through the ISP at `exposure` (1 = normal): NV21 (V first).
Yuv encode(float exposure) {
    Yuv out;
    out.y.resize(static_cast<size_t>(W) * H);
    out.uv.resize(static_cast<size_t>(W) * H / 2);
    std::vector<float> cb(static_cast<size_t>(W) * H), cr(cb.size());
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float rgb[3];
            scene(x, y, rgb);
            const float r = toGamma(rgb[0] * exposure), g = toGamma(rgb[1] * exposure), b = toGamma(rgb[2] * exposure);
            const float Y = 0.299f * r + 0.587f * g + 0.114f * b;
            out.y[static_cast<size_t>(y) * W + x] = static_cast<uint8_t>(std::lround(Y * 255));
            cb[static_cast<size_t>(y) * W + x] = (b - Y) / 1.772f;
            cr[static_cast<size_t>(y) * W + x] = (r - Y) / 1.402f;
        }
    for (int y = 0; y < H / 2; ++y)
        for (int x = 0; x < W / 2; ++x) {
            float u = 0, v = 0;
            for (int k = 0; k < 4; ++k) {
                const size_t i = static_cast<size_t>(2 * y + (k >> 1)) * W + 2 * x + (k & 1);
                u += cb[i] / 4;
                v += cr[i] / 4;
            }
            out.uv[static_cast<size_t>(y) * W + 2 * x] = static_cast<uint8_t>(std::clamp(std::lround(128 + v * 255), 0L, 255L));
            out.uv[static_cast<size_t>(y) * W + 2 * x + 1] = static_cast<uint8_t>(std::clamp(std::lround(128 + u * 255), 0L, 255L));
        }
    return out;
}

struct Region {
    int x0, y0, x1, y1;
};

double meanY(const Yuv& f, Region r) {
    double s = 0;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x) s += f.y[static_cast<size_t>(y) * W + x];
    return s / ((r.x1 - r.x0) * (r.y1 - r.y0));
}

double spreadY(const Yuv& f, Region r) {
    const double m = meanY(f, r);
    double s = 0;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x) {
            const double d = f.y[static_cast<size_t>(y) * W + x] - m;
            s += d * d;
        }
    return std::sqrt(s / ((r.x1 - r.x0) * (r.y1 - r.y0)));
}

double clipped(const Yuv& f, Region r) {
    int n = 0;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x) n += f.y[static_cast<size_t>(y) * W + x] >= 254;
    return static_cast<double>(n) / ((r.x1 - r.x0) * (r.y1 - r.y0));
}

// Hue angle of the chroma of a region, in degrees.
double hue(const Yuv& f, Region r) {
    double u = 0, v = 0;
    for (int y = r.y0 / 2; y < r.y1 / 2; ++y)
        for (int x = r.x0 / 2; x < r.x1 / 2; ++x) {
            v += f.uv[static_cast<size_t>(y) * W + 2 * x] - 128.0;
            u += f.uv[static_cast<size_t>(y) * W + 2 * x + 1] - 128.0;
        }
    return std::atan2(v, u) * 180 / M_PI;
}

}  // namespace

int main() {
    const float gain = std::exp2(1.6f);
    const Yuv normal = encode(1.0f);
    Yuv frame = encode(1.0f / gain);
    const Yuv under = frame;
    const Region room{340, 100, 480, 660}, window{600, 100, 980, 660}, red{140, 340, 260, 460};

    hyos::yuvtone::Stats st;
    hyos::yuvtone::Options o;
    o.gain = gain;
    check(hyos::yuvtone::apply(frame.frame(), o, &st, 4), "the tone runs");
    std::printf("mean %.1f -> %.1f, grid gain %.2f..%.2f, %.1f ms\n", st.meanBefore, st.meanAfter, st.minGain, st.maxGain,
                st.milliseconds);

    const double roomNormal = meanY(normal, room), roomUnder = meanY(under, room), roomOut = meanY(frame, room);
    std::printf("room luma: normal %.1f, under %.1f, toned %.1f\n", roomNormal, roomUnder, roomOut);
    check(std::fabs(roomOut - roomNormal) < 8.0, "the dark room comes back to its normal level");

    const double clipNormal = clipped(normal, window), clipOut = clipped(frame, window);
    const double spreadNormal = spreadY(normal, window), spreadOut = spreadY(frame, window);
    std::printf("window: clipped %.0f%% at normal, %.0f%% toned; texture spread %.1f at normal, %.1f toned (%.1f under)\n",
                clipNormal * 100, clipOut * 100, spreadNormal, spreadOut, spreadY(under, window));
    check(clipNormal > 0.5, "the normal exposure clips the window (the scene needs HDR)");
    check(clipOut < 0.01, "the toned window is not clipped");
    check(spreadOut > spreadNormal + 3.0, "the toned window keeps more texture than the normal exposure");

    const double hueUnder = hue(under, red), hueOut = hue(frame, red);
    std::printf("red hue: under %.1f, toned %.1f degrees; luma %.1f -> %.1f\n", hueUnder, hueOut, meanY(under, red),
                meanY(frame, red));
    check(std::fabs(hueOut - hueUnder) < 6.0, "the red keeps its hue");

    hyos::yuvtone::Options none;
    none.gain = 1.0f;
    Yuv copy = under;
    check(!hyos::yuvtone::apply(copy.frame(), none, nullptr, 2), "a gain of 1 is refused");
    return failures ? 1 : 0;
}
