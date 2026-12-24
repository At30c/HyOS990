// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: host test of the hwproc MFNR (plugins/hwproc/mfnr.cpp). A synthetic scene is cut at
// known offsets into a burst with noise, one blurred frame and one frame with a moving square; the
// merge must pick a sharp reference, find the offsets, lower the noise and not ghost the square.
// With a directory of dumps from the device (hwproc/<stamp>_in<i>_<w>x<h>.nv21) as arguments, it
// merges them and writes <dir>/merged_<w>x<h>.nv21 with the statistics.
// subpixelWarp: frames at fractional offsets merged with the integer alignment and with a CPU stand-in of
// the GDC warper (the warp step of mfnr.cpp, 3b).
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "../plugins/hwproc/mfnr.h"

using hyos::mfnr::Image;

namespace {

int failures = 0;
void check(bool ok, const char* what) {
    std::printf("%s: %s\n", ok ? "ok" : "FAIL", what);
    if (!ok) ++failures;
}

struct Owned {
    std::vector<uint8_t> data;
    Image im;
    Owned(int w, int h, int pad = 64) : data(static_cast<size_t>(w + pad) * h * 3 / 2) {
        im = {data.data(), data.data() + static_cast<size_t>(w + pad) * h, w, h, w + pad, w + pad};
    }
};

double psnrLuma(const Image& a, const Image& b, int margin) {
    double se = 0;
    long n = 0;
    for (int y = margin; y < a.height - margin; ++y)
        for (int x = margin; x < a.width - margin; ++x) {
            double d = a.y[y * a.stride + x] - b.y[y * b.stride + x];
            se += d * d;
            ++n;
        }
    return 10 * std::log10(255.0 * 255.0 / (se / n));
}

// The object of one frame (kMoving) tests the ghost rejection; softMoving blurs that frame a little so it is not
// picked as the reference.
void synthetic(int kMoving, bool softMoving, hyos::mfnr::Warper* warper = nullptr) {
    std::printf("-- object in frame %d%s%s\n", kMoving, softMoving ? " (soft)" : "", warper ? ", warped" : "");
    const int W = 1024, H = 768, M = 48, CW = W + 2 * M, CH = H + 2 * M;
    // Canvas: smooth gradients, sinusoid texture, sharp edges.
    std::vector<uint8_t> canvas(static_cast<size_t>(CW) * CH), cu(static_cast<size_t>(CW) * CH), cv(cu.size());
    std::mt19937 rng(7);
    for (int y = 0; y < CH; ++y)
        for (int x = 0; x < CW; ++x) {
            double v = 90 + 50 * std::sin(x * 0.07) * std::cos(y * 0.05) + 0.05 * x;
            if (((x / 37) + (y / 29)) % 2) v += 40;
            canvas[y * CW + x] = static_cast<uint8_t>(std::clamp(v, 0.0, 255.0));
            cu[y * CW + x] = static_cast<uint8_t>(128 + 30 * std::sin(x * 0.01));
            cv[y * CW + x] = static_cast<uint8_t>(128 + 30 * std::cos(y * 0.013));
        }
    const int offs[6][2] = {{0, 0}, {5, -3}, {-7, 4}, {12, 9}, {-2, -11}, {3, 6}};
    std::normal_distribution<double> noise(0, 8);
    std::vector<Owned> frames;
    for (int i = 0; i < 6; ++i) {
        frames.emplace_back(W, H);
        Image& f = frames.back().im;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                int cx = x + M + offs[i][0], cy = y + M + offs[i][1];
                double v = canvas[cy * CW + cx];
                if (softMoving && i == kMoving) {  // slightly soft frame: 3x3 box
                    double s = 0;
                    for (int k = -1; k <= 1; ++k)
                        for (int j = -1; j <= 1; ++j) s += canvas[(cy + k) * CW + cx + j];
                    v = s / 9;
                }
                if (i == 4) {  // blurred frame: 5x5 box
                    double s = 0;
                    for (int k = -2; k <= 2; ++k)
                        for (int j = -2; j <= 2; ++j) s += canvas[(cy + k) * CW + cx + j];
                    v = s / 25;
                }
                if (i == kMoving && x >= 400 - offs[i][0] && x < 520 - offs[i][0] && y >= 300 - offs[i][1] &&
                    y < 420 - offs[i][1])
                    v = 250;  // an object present in this frame only
                f.y[y * f.stride + x] = static_cast<uint8_t>(std::clamp(v + noise(rng), 0.0, 255.0));
            }
        for (int y = 0; y < H / 2; ++y)
            for (int x = 0; x < W / 2; ++x) {
                int cx = 2 * x + M + offs[i][0], cy = 2 * y + M + offs[i][1];
                f.uv[y * f.uvStride + 2 * x] = static_cast<uint8_t>(std::clamp(cv[cy * CW + cx] + noise(rng) / 2, 0.0, 255.0));
                f.uv[y * f.uvStride + 2 * x + 1] = static_cast<uint8_t>(std::clamp(cu[cy * CW + cx] + noise(rng) / 2, 0.0, 255.0));
            }
    }
    std::vector<Image> images;
    for (auto& f : frames) images.push_back(f.im);
    double scores[16];
    int sharp = hyos::mfnr::sharpest(images, scores);
    check(sharp != 4, "BSS does not pick the blurred frame");

    // The merge picks its own reference; the checks below work in the coordinates of the one it reports.
    Owned out(W, H, 32);
    hyos::mfnr::Stats st;
    bool ok = hyos::mfnr::merge(images, out.im, &st, 4, nullptr, warper);
    check(ok, "merge runs");
    if (warper) check(st.warped, "the warper was used");
    std::printf("reference %d, %.0f ms, noise bins:", st.reference, st.milliseconds);
    for (double n : st.noise) std::printf(" %.1f", n);
    std::printf("\n");
    for (int i = 0; i < st.frames; ++i)
        std::printf("  frame %d: sharpness %.1f offset %+d,%+d weight %.2f\n", i, st.sharpness[i], st.globalDx[i],
                    st.globalDy[i], st.meanWeight[i]);
    int r = st.reference;
    bool offsetsOk = true;
    for (int i = 0; i < 6; ++i)
        offsetsOk = offsetsOk && std::abs(st.globalDx[i] - (offs[r][0] - offs[i][0])) <= 2 &&
                    std::abs(st.globalDy[i] - (offs[r][1] - offs[i][1])) <= 2;
    // The global offset is the 1/4 scale search (multiples of 4); the tiles refine it to 1 px.
    check(offsetsOk, "global offsets found within 2 px");
    // Clean image in the reference's coordinates.
    Owned cleanRef(W, H);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            int cx = x + M + offs[r][0], cy = y + M + offs[r][1];
            cleanRef.im.y[y * cleanRef.im.stride + x] = canvas[cy * CW + cx];
        }
    Owned truth(W, H);  // what the result should show: the clean scene plus the reference's own object
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            bool object = r == kMoving && x >= 400 - offs[r][0] && x < 520 - offs[r][0] &&
                          y >= 300 - offs[r][1] && y < 420 - offs[r][1];
            truth.im.y[y * truth.im.stride + x] = object ? 250 : cleanRef.im.y[y * cleanRef.im.stride + x];
        }
    double before = psnrLuma(images[r], truth.im, 24), after = psnrLuma(out.im, truth.im, 24);
    std::printf("PSNR reference %.2f dB, merged %.2f dB\n", before, after);
    check(after > before + 4.0, "merge gains more than 4 dB");
    // The object of one frame must not ghost into the result, and must stay whole if that frame is
    // the reference (reference coordinates).
    double s = 0, mean = 0;
    int n = 0;
    for (int y = 300 - offs[r][1] + 8; y < 420 - offs[r][1] - 8; ++y)
        for (int x = 400 - offs[r][0] + 8; x < 520 - offs[r][0] - 8; ++x) {
            s += std::abs(out.im.y[y * out.im.stride + x] - cleanRef.im.y[y * cleanRef.im.stride + x]);
            mean += out.im.y[y * out.im.stride + x];
            ++n;
        }
    if (r != kMoving) {
        std::printf("object area mean error %.2f\n", s / n);
        check(s / n < 6.0, "no ghost of the object of one frame");
    } else {
        std::printf("object area mean %.1f\n", mean / n);
        check(mean / n > 240, "the reference's own object stays whole");
    }
}
std::unique_ptr<hyos::mfnr::Warper> makeCpuWarper();

// With HYOS_MFNR_WARP set in the environment the dumps are merged through the CPU stand-in of the GDC warp
// (merged_warp_<w>x<h>.nv21), to compare with the device's GDC output and the integer merge.
int fromDumps(int argc, char** argv) {
    std::vector<std::vector<uint8_t>> data;
    std::vector<Image> images;
    int w = 0, h = 0;
    for (int i = 1; i < argc; ++i) {
        int fw, fh;
        const char* name = std::strrchr(argv[i], '_');
        if (!name || std::sscanf(name, "_%dx%d", &fw, &fh) != 2) {
            std::fprintf(stderr, "%s: no _WxH in the name\n", argv[i]);
            return 2;
        }
        FILE* f = std::fopen(argv[i], "rb");
        if (!f) return 2;
        data.emplace_back(static_cast<size_t>(fw) * fh * 3 / 2);
        size_t got = std::fread(data.back().data(), 1, data.back().size(), f);
        std::fclose(f);
        if (got != data.back().size()) return 2;
        images.push_back({data.back().data(), data.back().data() + static_cast<size_t>(fw) * fh, fw, fh, fw, fw});
        w = fw;
        h = fh;
    }
    std::vector<uint8_t> outData(static_cast<size_t>(w) * h * 3 / 2);
    Image out{outData.data(), outData.data() + static_cast<size_t>(w) * h, w, h, w, w};
    hyos::mfnr::Stats st;
    const bool warp = std::getenv("HYOS_MFNR_WARP") != nullptr;
    std::unique_ptr<hyos::mfnr::Warper> warper = warp ? makeCpuWarper() : nullptr;
    if (!hyos::mfnr::merge(images, out, &st, 8, nullptr, warper.get())) return 1;
    std::printf("reference %d, %.0f ms%s\n", st.reference, st.milliseconds, st.warped ? ", warped" : "");
    for (int i = 0; i < st.frames; ++i)
        std::printf("  frame %d: sharpness %.1f offset %+d,%+d weight %.2f\n", i, st.sharpness[i], st.globalDx[i],
                    st.globalDy[i], st.meanWeight[i]);
    std::string path = std::string(argv[1]);
    path = path.substr(0, path.find_last_of('/') + 1) + (warp ? "merged_warp_" : "merged_") + std::to_string(w) + "x" + std::to_string(h) + ".nv21";
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return 1;
    std::fwrite(outData.data(), 1, outData.size(), f);
    std::fclose(f);
    std::printf("wrote %s\n", path.c_str());
    return 0;
}

// The night photo burst: the first frames keep the preview's short exposure (half the light here) and
// are the sharpest. They must be left out, and the reference must be a long frame.
void exposureFilter() {
    std::printf("-- two short frames in a long burst\n");
    const int W = 512, H = 384;
    std::mt19937 rng(11);
    std::vector<Owned> frames;
    double longMean = 0;
    for (int i = 0; i < 6; ++i) {
        const bool shortFrame = i < 2;
        std::normal_distribution<double> noise(0, shortFrame ? 1 : 8);
        frames.emplace_back(W, H);
        Image& f = frames.back().im;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double v = 120 + 60 * std::sin(x * 0.09) * std::cos(y * 0.07);
                if (shortFrame) v *= 0.5;
                v = std::clamp(v + noise(rng), 0.0, 255.0);
                f.y[y * f.stride + x] = static_cast<uint8_t>(v);
                if (!shortFrame) longMean += v;
            }
        for (int y = 0; y < H / 2; ++y)
            for (int x = 0; x < W; ++x) f.uv[y * f.uvStride + x] = 128;
    }
    longMean /= 4.0 * W * H;
    std::vector<Image> images;
    for (auto& f : frames) images.push_back(f.im);
    Owned out(W, H, 32);
    hyos::mfnr::Stats st;
    check(hyos::mfnr::merge(images, out.im, &st, 4), "merge runs");
    std::printf("left out %d, reference %d, levels %.0f %.0f %.0f %.0f %.0f %.0f\n", st.leftOut, st.reference, st.level[0],
                st.level[1], st.level[2], st.level[3], st.level[4], st.level[5]);
    check(st.leftOut == 2, "the two short frames are left out");
    check(st.reference >= 2, "the reference is a long frame");
    check(st.meanWeight[0] == 0 && st.meanWeight[1] == 0, "the short frames have no weight");
    double sum = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) sum += out.im.y[y * out.im.stride + x];
    const double mean = sum / (static_cast<double>(W) * H);
    std::printf("merged mean %.1f, long frames %.1f\n", mean, longMean);
    check(std::fabs(mean - longMean) < 2.0, "the merged level is the long frames'");
}

// A CPU stand-in for the GDC warper: bilinear resampling by the field (point (i, j) at (j W / 32, i H / 32),
// bilinear between the points), edges clamped.
class CpuWarper final : public hyos::mfnr::Warper {
public:
    const char* name() const override { return "CPU test warper"; }
    bool warp(const std::vector<Image>& frames, const std::vector<int>& which,
              const std::vector<hyos::mfnr::Field>& fields, std::vector<Image>& warped) override {
        warped = frames;
        for (int i : which) {
            const Image& f = frames[i];
            owned_.emplace_back(new Owned(f.width, f.height, 0));
            Image& o = owned_.back()->im;
            const int W = f.width, H = f.height;
            auto at = [&](const hyos::mfnr::Field& g, double x, double y, double* dx, double* dy) {
                const double gx = std::clamp(x * 32.0 / W, 0.0, 32.0), gy = std::clamp(y * 32.0 / H, 0.0, 32.0);
                const int b = std::min(31, static_cast<int>(gx)), a = std::min(31, static_cast<int>(gy));
                const double fx = gx - b, fy = gy - a;
                auto mix = [&](const float (*m)[hyos::mfnr::kFieldSize]) {
                    return (m[a][b] * (1 - fx) + m[a][b + 1] * fx) * (1 - fy) + (m[a + 1][b] * (1 - fx) + m[a + 1][b + 1] * fx) * fy;
                };
                *dx = mix(g.dx);
                *dy = mix(g.dy);
            };
            auto sample = [](const uint8_t* p, int stride, int w, int h, int step, int c, double x, double y) {
                x = std::clamp(x, 0.0, w - 1.0);
                y = std::clamp(y, 0.0, h - 1.0);
                const int x0 = std::min(w - 2, static_cast<int>(x)), y0 = std::min(h - 2, static_cast<int>(y));
                const double fx = x - x0, fy = y - y0;
                auto v = [&](int xx, int yy) { return static_cast<double>(p[yy * stride + xx * step + c]); };
                return (v(x0, y0) * (1 - fx) + v(x0 + 1, y0) * fx) * (1 - fy) + (v(x0, y0 + 1) * (1 - fx) + v(x0 + 1, y0 + 1) * fx) * fy;
            };
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    double dx, dy;
                    at(fields[i], x, y, &dx, &dy);
                    o.y[y * o.stride + x] = static_cast<uint8_t>(std::lround(sample(f.y, f.stride, W, H, 1, 0, x + dx, y + dy)));
                }
            for (int y = 0; y < H / 2; ++y)
                for (int x = 0; x < W / 2; ++x) {
                    double dx, dy;
                    at(fields[i], 2 * x + 1, 2 * y + 1, &dx, &dy);
                    for (int c = 0; c < 2; ++c)
                        o.uv[y * o.uvStride + 2 * x + c] = static_cast<uint8_t>(
                            std::lround(sample(f.uv, f.uvStride, W / 2, H / 2, 2, c, x + dx / 2, y + dy / 2)));
                }
            warped[i] = o;
        }
        return true;
    }

private:
    std::vector<std::unique_ptr<Owned>> owned_;
};

std::unique_ptr<hyos::mfnr::Warper> makeCpuWarper() { return std::make_unique<CpuWarper>(); }

// Frames cut from a continuous scene at fractions of a pixel: the integer alignment leaves up to half a
// pixel, the warp takes it out, so the warped merge must come out sharper (closer to the scene).
void subpixelWarp() {
    std::printf("-- frames at fractional offsets, integer alignment against the warp\n");
    const int W = 1024, H = 768;
    const double ox[] = {0.0, 1.5, -2.25, 0.5, -1.75, 2.75}, oy[] = {0.0, -0.5, 0.75, 2.5, -1.25, 1.5};
    auto scene = [](double x, double y) {
        return 110 + 45 * std::sin(x * 0.21) * std::cos(y * 0.17) + 30 * std::sin(x * 0.05 + y * 0.08) + 0.04 * x;
    };
    std::mt19937 rng(5);
    std::normal_distribution<double> noise(0, 6);
    std::vector<Owned> frames;
    for (int k = 0; k < 6; ++k) {
        frames.emplace_back(W, H);
        Image& f = frames.back().im;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                f.y[y * f.stride + x] = static_cast<uint8_t>(std::clamp(scene(x + ox[k], y + oy[k]) + noise(rng), 0.0, 255.0));
        for (int y = 0; y < H / 2; ++y)
            for (int x = 0; x < W; ++x) f.uv[y * f.uvStride + x] = 128;
    }
    std::vector<Image> images;
    for (auto& f : frames) images.push_back(f.im);
    auto truthFor = [&](int ref) {
        Owned t(W, H, 0);
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x)
                t.im.y[y * t.im.stride + x] = static_cast<uint8_t>(std::clamp(std::lround(scene(x + ox[ref], y + oy[ref])), 0L, 255L));
        return t;
    };
    Owned plain(W, H, 0), warpedOut(W, H, 0);
    hyos::mfnr::Stats a, b;
    check(hyos::mfnr::merge(images, plain.im, &a, 4), "integer merge runs");
    CpuWarper warper;
    check(hyos::mfnr::merge(images, warpedOut.im, &b, 4, nullptr, &warper), "warped merge runs");
    check(b.warped, "the warper was used");
    check(a.reference == b.reference, "the same reference");
    Owned truth = truthFor(b.reference);
    const double pr = psnrLuma(images[b.reference], truth.im, 32), pa = psnrLuma(plain.im, truth.im, 32),
                 pb = psnrLuma(warpedOut.im, truth.im, 32);
    std::printf("PSNR reference %.2f dB, integer merge %.2f dB, warped merge %.2f dB; mean fraction %.3f px, warp %.0f ms\n",
                pr, pa, pb, b.subpixel, b.warpMilliseconds);
    check(pb > pa + 0.5, "the warp gains over the integer alignment");
    check(pb > pr + 2.0, "the warped merge is cleaner than the reference");
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 1) return fromDumps(argc, argv);
    synthetic(1, false);
    synthetic(3, true);
    exposureFilter();
    subpixelWarp();
    {
        CpuWarper warper;
        synthetic(1, false, &warper);
        synthetic(3, true, &warper);
    }
    return failures ? 1 : 0;
}
