// HyOS990: host test of the RAW to YUV development (plugins/hwproc/raw2yuv.h, CPU reference).
// A synthetic linear scene goes backwards through the camera (lens fall-off, white balance gains,
// Bayer mosaic, 10-bit quantization) and is developed again; the output is checked against the
// scene's own YUV. By At30c, GPL-3.0-or-later.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../plugins/hwproc/raw2yuv.h"

using namespace hyos::raw2yuv;

namespace {

int failures = 0;

void check(bool ok, const char* what) {
    printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

struct Rgb {
    float r, g, b;
};

// The scene: smooth colour gradients, a grey ramp, saturated patches and a sharp edge.
Rgb scene(int x, int y, int w, int h) {
    const float u = static_cast<float>(x) / w, v = static_cast<float>(y) / h;
    if (v < 0.25f) return {u, u, u};                                    // grey ramp
    if (v < 0.5f) return {0.6f * u, 0.3f + 0.3f * v, 0.6f * (1 - u)};    // colour gradient
    if (v < 0.75f) {                                                     // patches with edges
        static const Rgb kPatch[6] = {{0.5f, 0.1f, 0.1f}, {0.1f, 0.5f, 0.1f}, {0.1f, 0.1f, 0.5f},
                                      {0.5f, 0.5f, 0.1f}, {0.4f, 0.4f, 0.4f}, {0.05f, 0.05f, 0.05f}};
        return kPatch[std::min(static_cast<int>(u * 6), 5)];
    }
    return {2.0f, 2.0f, 2.0f};  // blown highlight (clips after white balance)
}

// Lens fall-off of the synthetic camera and the map that corrects it (17x13, [R Ge Go B]).
float falloff(float x, float y, int c) {
    const float r2 = (x - 0.5f) * (x - 0.5f) + (y - 0.5f) * (y - 0.5f);
    return 1.0f / (1.0f + (1.4f + 0.1f * c) * r2);
}

// Full-range BT.601 YUV of a scene colour through the sRGB curve.
void yuvOf(Rgb s, float* y, float* cb, float* cr) {
    auto enc = [](float v) {
        v = std::fmin(std::fmax(v, 0.0f), 1.0f);
        return v <= 0.0031308f ? 12.92f * v : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f;
    };
    const float r = enc(s.r), g = enc(s.g), b = enc(s.b);
    *y = 255 * (0.299f * r + 0.587f * g + 0.114f * b);
    *cb = 128 + 255 * (-0.168736f * r - 0.331264f * g + 0.5f * b);
    *cr = 128 + 255 * (0.5f * r - 0.418688f * g - 0.081312f * b);
}

struct Result {
    std::vector<uint8_t> y, uv;
};

// Mosaics the scene for `cfa` (gains `gains`, fall-off on) and develops it with `params`.
Result run(int w, int h, int cfa, const float gains[4], Params params, bool flat = false) {
    std::vector<uint16_t> raw(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const Rgb s = flat ? Rgb{0.4f, 0.4f, 0.4f} : scene(x, y, w, h);
            const int c = channelOf(cfa, x, y);
            const float colour = c == 0 ? s.r : (c == 3 ? s.b : s.g);
            const float v = colour / gains[c] * falloff(static_cast<float>(x) / (w - 1), static_cast<float>(y) / (h - 1), c);
            raw[static_cast<size_t>(y) * w + x] = static_cast<uint16_t>(std::fmin(std::lround(v * 1023), 1023));
        }
    }
    params.cfa = cfa;
    for (int c = 0; c < 4; ++c) params.gains[c] = gains[c];
    Result result;
    result.y.resize(static_cast<size_t>(w) * h);
    result.uv.resize(static_cast<size_t>(w) * h / 2);
    YuvImage out{result.y.data(), result.uv.data(), w, h, w, w, true};
    RawImage in{raw.data(), w, h, w};
    if (!createCpu(4)->develop(in, params, out)) {
        check(false, "develop");
        exit(1);
    }
    return result;
}

Params shadingParams() {
    Params p;
    p.lscWidth = 17;
    p.lscHeight = 13;
    for (int gy = 0; gy < 13; ++gy) {
        for (int gx = 0; gx < 17; ++gx) {
            for (int c = 0; c < 4; ++c) p.lsc.push_back(1.0f / falloff(gx / 16.0f, gy / 12.0f, c));
        }
    }
    return p;
}

// Luma and chroma PSNR of a developed scene against the scene, away from the band and patch edges.
void psnr(const Result& r, int w, int h, double* psnrY, double* psnrC) {
    double se = 0, seC = 0;
    long n = 0, nC = 0;
    for (int y = 4; y < h * 3 / 4 - 4; ++y) {
        if (std::abs(y - h / 4) < 4 || std::abs(y - h / 2) < 4) continue;  // band edges
        for (int x = 4; x < w - 4; ++x) {
            const int inPatch = (x * 6) % w;  // position inside a patch, in 1/6 pixels
            if (y >= h / 2 && (inPatch < 30 || inPatch > w - 30)) continue;  // patch edges
            float ey, ecb, ecr;
            yuvOf(scene(x, y, w, h), &ey, &ecb, &ecr);
            const double d = r.y[static_cast<size_t>(y) * w + x] - ey;
            se += d * d;
            ++n;
            if ((x & 1) == 0 && (y & 1) == 0) {
                Rgb s[4] = {scene(x, y, w, h), scene(x + 1, y, w, h), scene(x, y + 1, w, h), scene(x + 1, y + 1, w, h)};
                float cb = 0, cr = 0;
                for (const Rgb& c : s) {
                    float yy, b, rr;
                    yuvOf(c, &yy, &b, &rr);
                    cb += b / 4;
                    cr += rr / 4;
                }
                const uint8_t* uv = &r.uv[static_cast<size_t>(y / 2) * w + x];
                seC += (uv[1] - cb) * (uv[1] - cb) + (uv[0] - cr) * (uv[0] - cr);
                nC += 2;
            }
        }
    }
    *psnrY = 10 * std::log10(255.0 * 255.0 / (se / n));
    *psnrC = 10 * std::log10(255.0 * 255.0 / (seC / nC));
}

}  // namespace

int main() {
    const int w = 640, h = 480;
    const float gains[4] = {1.9f, 1.0f, 1.0f, 2.1f};
    const Params p = shadingParams();

    // 1. Accuracy against the scene, away from the patch edges and the highlight band.
    Result r = run(w, h, 1, gains, p);
    double psnrY, psnrC;
    psnr(r, w, h, &psnrY, &psnrC);
    printf("luma PSNR %.1f dB, chroma PSNR %.1f dB\n", psnrY, psnrC);
    check(psnrY > 38 && psnrC > 38, "developed scene matches the scene (PSNR > 38 dB)");

    // 2. The grey ramp stays grey (white balance and the demosaic do not tint it).
    double tint = 0;
    for (int y = 8; y < h / 4 - 8; y += 2) {
        for (int x = 8; x < w - 8; x += 2) {
            const uint8_t* uv = &r.uv[static_cast<size_t>(y / 2) * w + x];
            tint = std::fmax(tint, std::fmax(std::fabs(uv[0] - 128.0), std::fabs(uv[1] - 128.0)));
        }
    }
    printf("grey ramp: largest chroma offset %.0f\n", tint);
    check(tint <= 2, "grey ramp neutral (chroma within 2)");

    // 3. The blown highlight is neutral white (clip after the gains, not before).
    const uint8_t* hi = &r.uv[static_cast<size_t>(h * 7 / 8 / 2) * w + w / 2];
    const uint8_t hy = r.y[static_cast<size_t>(h * 7 / 8) * w + w / 2];
    printf("highlight: Y %u, V %u, U %u\n", hy, hi[0], hi[1]);
    check(hy >= 253 && std::abs(hi[0] - 128) <= 1 && std::abs(hi[1] - 128) <= 1, "highlight neutral white");

    // 4. A flat field is flat once the shading map is applied (and not without it).
    Result f = run(w, h, 1, gains, p, true);
    Result raw = run(w, h, 1, gains, Params(), true);
    auto spread = [&](const Result& res) {
        int lo = 255, hi = 0;
        for (int y = 2; y < h - 2; ++y) {
            for (int x = 2; x < w - 2; ++x) {
                lo = std::min<int>(lo, res.y[static_cast<size_t>(y) * w + x]);
                hi = std::max<int>(hi, res.y[static_cast<size_t>(y) * w + x]);
            }
        }
        return hi - lo;
    };
    printf("flat field luma spread: %d with the map, %d without\n", spread(f), spread(raw));
    check(spread(f) <= 2 && spread(raw) > 30, "lens shading corrected");

    // 5. Every colour filter arrangement develops the scene as well (the sharp edges differ, as
    // each pattern samples them at other positions, so each is measured against the scene).
    for (int cfa = 0; cfa < 4; ++cfa) {
        double y, c;
        psnr(run(w, h, cfa, gains, p), w, h, &y, &c);
        printf("cfa %d: luma PSNR %.1f dB, chroma PSNR %.1f dB\n", cfa, y, c);
        check(y > 38 && c > 38, "colour filter arrangement handled");
    }

    // 6. NV12 is NV21 with the chroma bytes exchanged.
    {
        Params q = p;
        std::vector<uint16_t> raw16(static_cast<size_t>(w) * h, 300);
        std::vector<uint8_t> y1(w * h), uv1(w * h / 2), y2(w * h), uv2(w * h / 2);
        YuvImage a{y1.data(), uv1.data(), w, h, w, w, true}, b{y2.data(), uv2.data(), w, h, w, w, false};
        q.gains[0] = 2.5f;
        auto cpu = createCpu(2);
        cpu->develop(RawImage{raw16.data(), w, h, w}, q, a);
        cpu->develop(RawImage{raw16.data(), w, h, w}, q, b);
        bool same = y1 == y2;
        for (size_t i = 0; i + 1 < uv1.size(); i += 2) same = same && uv1[i] == uv2[i + 1] && uv1[i + 1] == uv2[i];
        check(same && uv1[0] != uv1[1], "NV12 / NV21 order");
    }

    // 7. Local tone map: a grey window (0.7) beside a dark room (0.006, 7 stops lower), both with a
    // +-30% texture. The room must come up, the window stay, the room's texture survive, the
    // edge leave no wide halo, and a scene of low range get no gain at all.
    {
        const int W = 1280, H = 960;
        auto hdrScene = [&](int x, int y) {
            const float texture = 1.0f + 0.3f * std::sin(x * 0.21f) * std::sin(y * 0.17f);
            return (x < W / 2 ? 0.7f : 0.006f) * texture;
        };
        std::vector<uint16_t> raw16(static_cast<size_t>(W) * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                raw16[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(std::lround(hdrScene(x, y) * 1023));
        const RawImage in{raw16.data(), W, H, W};
        auto develop = [&](const Params& q, std::vector<uint8_t>* y, std::vector<uint8_t>* uv) {
            y->assign(static_cast<size_t>(W) * H, 0);
            uv->assign(static_cast<size_t>(W) * H / 2, 0);
            YuvImage out{y->data(), uv->data(), W, H, W, W, true};
            return createCpu(4)->develop(in, q, out);
        };
        // Mean and spread of the luma over the columns [x0, x1) of the middle rows.
        auto stats = [&](const std::vector<uint8_t>& y, int x0, int x1, double* mean, double* sd) {
            double s = 0, s2 = 0;
            long n = 0;
            for (int r = H / 4; r < 3 * H / 4; ++r)
                for (int x = x0; x < x1; ++x) {
                    const double v = y[static_cast<size_t>(r) * W + x];
                    s += v;
                    s2 += v * v;
                    ++n;
                }
            *mean = s / n;
            *sd = std::sqrt(std::max(0.0, s2 / n - *mean * *mean));
        };
        Params plain;
        Params mapped;
        LocalToneStats ls;
        const bool made = localToneMap(in, &mapped, LocalTone(), &ls);
        printf("local tone: range %.1f stops, max gain %.1f, mean %.4f -> %.4f\n", ls.rangeStops, ls.maxGain,
               ls.meanBefore, ls.meanAfter);
        check(made && ls.rangeStops > 6, "local tone map made, scene range measured");
        std::vector<uint8_t> y0, uv0, y1, uv1;
        check(develop(plain, &y0, &uv0) && develop(mapped, &y1, &uv1), "develop with and without the map");
        double roomMean0, roomSd0, roomMean1, roomSd1, winMean0, winSd0, winMean1, winSd1;
        stats(y0, W * 3 / 4, W - 16, &roomMean0, &roomSd0);
        stats(y1, W * 3 / 4, W - 16, &roomMean1, &roomSd1);
        stats(y0, 16, W / 4, &winMean0, &winSd0);
        stats(y1, 16, W / 4, &winMean1, &winSd1);
        printf("room luma %.1f -> %.1f (texture sd %.1f -> %.1f), window %.1f -> %.1f\n", roomMean0, roomMean1,
               roomSd0, roomSd1, winMean0, winMean1);
        check(roomMean1 > roomMean0 + 40, "the dark room is lifted");
        check(std::fabs(winMean1 - winMean0) <= 3, "the bright window keeps its level");
        check(roomSd1 > 1.5 * roomSd0, "the room's texture survives the lift");
        // Halo: 96 px (3 cells) from the edge, both sides close to their far values.
        double nearWin, nearWinSd, nearRoom, nearRoomSd;
        stats(y1, W / 2 - 112, W / 2 - 96, &nearWin, &nearWinSd);
        stats(y1, W / 2 + 96, W / 2 + 112, &nearRoom, &nearRoomSd);
        printf("next to the edge: window %.1f (far %.1f), room %.1f (far %.1f)\n", nearWin, winMean1, nearRoom,
               roomMean1);
        check(std::fabs(nearWin - winMean1) <= 6 && std::fabs(nearRoom - roomMean1) <= 0.15 * roomMean1,
              "no wide halo at the edge");
        double tint = 0;
        for (int r = H / 4; r < 3 * H / 4; r += 2)
            for (int x = W * 3 / 4; x < W - 16; x += 2) {
                const uint8_t* uv = &uv1[static_cast<size_t>(r / 2) * W + x];
                tint = std::fmax(tint, std::fmax(std::fabs(uv[0] - 128.0), std::fabs(uv[1] - 128.0)));
            }
        check(tint <= 2, "the lifted room stays grey");
        // Low range: the window texture alone.
        std::vector<uint16_t> flat16(static_cast<size_t>(W) * H);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                flat16[static_cast<size_t>(y) * W + x] = static_cast<uint16_t>(std::lround(hdrScene(x % (W / 2), y) * 1023));
        Params low;
        LocalToneStats lowStats;
        localToneMap(RawImage{flat16.data(), W, H, W}, &low, LocalTone(), &lowStats);
        printf("low range scene: range %.1f stops, max gain %.2f\n", lowStats.rangeStops, lowStats.maxGain);
        check(lowStats.maxGain < 1.01, "a scene of low range gets no gain");
    }

    printf(failures == 0 ? "raw2yuv test passed\n" : "raw2yuv test FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
