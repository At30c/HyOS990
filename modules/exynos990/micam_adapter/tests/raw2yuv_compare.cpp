// HyOS990: host comparison of a developed frame (hyos_raw2yuv output, NV21) with the Samsung
// ISP's own YUV of the same moment (session probe dump, I420), and BMP pictures of both.
//   raw2yuv_compare OURS.nv21 W H ISP.i420 W2 H2 OUTDIR
// Ours is area-averaged down to the ISP size. Prints the mean Y/Cb/Cr of both, an 8x6 grid of
// their differences, luma percentiles, and a tone curve that maps our luma histogram onto the
// ISP's (64 points over linear [0, 1], composed with the sRGB curve: the `tone` line of the
// hyos_raw2yuv parameters). Writes OUTDIR/ours.bmp and OUTDIR/isp.bmp.
// By At30c, GPL-3.0-or-later.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {

struct Plane {
    int w = 0, h = 0;
    std::vector<float> y, cb, cr;  // chroma at full size (upsampled by replication)
};

bool load(const char* path, size_t bytes, std::vector<uint8_t>& data) {
    FILE* f = fopen(path, "rb");
    if (f == nullptr) return false;
    data.resize(bytes);
    const bool ok = fread(data.data(), 1, bytes, f) == bytes;
    fclose(f);
    return ok;
}

// NV21 (V first) at w x h, area-averaged down to tw x th.
Plane fromNv21(const std::vector<uint8_t>& d, int w, int h, int tw, int th) {
    Plane p;
    p.w = tw;
    p.h = th;
    p.y.assign(static_cast<size_t>(tw) * th, 0);
    p.cb = p.cr = p.y;
    std::vector<float> n(p.y.size(), 0);
    const uint8_t* uv = d.data() + static_cast<size_t>(w) * h;
    for (int y = 0; y < h; ++y) {
        const int ty = static_cast<int>(static_cast<long>(y) * th / h);
        for (int x = 0; x < w; ++x) {
            const size_t t = static_cast<size_t>(ty) * tw + static_cast<int>(static_cast<long>(x) * tw / w);
            const uint8_t* c = uv + static_cast<size_t>(y / 2) * w + (x & ~1);
            p.y[t] += d[static_cast<size_t>(y) * w + x];
            p.cr[t] += c[0];
            p.cb[t] += c[1];
            n[t] += 1;
        }
    }
    for (size_t i = 0; i < n.size(); ++i) {
        p.y[i] /= n[i];
        p.cb[i] /= n[i];
        p.cr[i] /= n[i];
    }
    return p;
}

Plane fromI420(const std::vector<uint8_t>& d, int w, int h) {
    Plane p;
    p.w = w;
    p.h = h;
    const uint8_t* u = d.data() + static_cast<size_t>(w) * h;
    const uint8_t* v = u + static_cast<size_t>(w / 2) * (h / 2);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            p.y.push_back(d[static_cast<size_t>(y) * w + x]);
            p.cb.push_back(u[static_cast<size_t>(y / 2) * (w / 2) + x / 2]);
            p.cr.push_back(v[static_cast<size_t>(y / 2) * (w / 2) + x / 2]);
        }
    }
    return p;
}

// 24-bit BMP from full-range BT.601 YCbCr.
bool writeBmp(const std::string& path, const Plane& p) {
    FILE* f = fopen(path.c_str(), "wb");
    if (f == nullptr) return false;
    const int row = (p.w * 3 + 3) & ~3;
    const uint32_t size = 54 + static_cast<uint32_t>(row) * p.h;
    uint8_t header[54] = {'B', 'M'};
    auto put32 = [&](int at, uint32_t v) {
        for (int i = 0; i < 4; ++i) header[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    put32(2, size);
    put32(10, 54);
    put32(14, 40);
    put32(18, p.w);
    put32(22, p.h);
    header[26] = 1;
    header[28] = 24;
    put32(34, size - 54);
    fwrite(header, 1, 54, f);
    std::vector<uint8_t> line(row, 0);
    auto byte = [](float v) { return static_cast<uint8_t>(std::clamp(std::lround(v), 0L, 255L)); };
    for (int y = p.h - 1; y >= 0; --y) {
        for (int x = 0; x < p.w; ++x) {
            const size_t i = static_cast<size_t>(y) * p.w + x;
            const float Y = p.y[i], cb = p.cb[i] - 128, cr = p.cr[i] - 128;
            line[x * 3 + 2] = byte(Y + 1.402f * cr);
            line[x * 3 + 1] = byte(Y - 0.344136f * cb - 0.714136f * cr);
            line[x * 3 + 0] = byte(Y + 1.772f * cb);
        }
        fwrite(line.data(), 1, row, f);
    }
    return fclose(f) == 0;
}

double mean(const std::vector<float>& v) {
    double s = 0;
    for (float x : v) s += x;
    return s / v.size();
}

// The luma value at each of 256 quantiles.
std::vector<float> quantiles(std::vector<float> v) {
    std::sort(v.begin(), v.end());
    std::vector<float> q(256);
    for (int i = 0; i < 256; ++i) q[i] = v[std::min(v.size() - 1, static_cast<size_t>((i + 0.5) / 256 * v.size()))];
    return q;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 8) {
        fprintf(stderr, "usage: %s OURS.nv21 W H ISP.i420 W2 H2 OUTDIR\n", argv[0]);
        return 2;
    }
    const int w = atoi(argv[2]), h = atoi(argv[3]), w2 = atoi(argv[5]), h2 = atoi(argv[6]);
    std::vector<uint8_t> a, b;
    if (!load(argv[1], static_cast<size_t>(w) * h * 3 / 2, a) || !load(argv[4], static_cast<size_t>(w2) * h2 * 3 / 2, b)) {
        fprintf(stderr, "cannot read the frames\n");
        return 1;
    }
    const Plane ours = fromNv21(a, w, h, w2, h2), isp = fromI420(b, w2, h2);
    printf("mean   ours Y %.1f Cb %.1f Cr %.1f | isp Y %.1f Cb %.1f Cr %.1f\n", mean(ours.y), mean(ours.cb),
           mean(ours.cr), mean(isp.y), mean(isp.cb), mean(isp.cr));
    // Framing: the correlation of the two lumas over the central half, ours scaled about the centre
    // by s (the ISP output may be a crop) and shifted by (dx, dy) ISP pixels.
    {
        double best = -2, bs = 1;
        int bx = 0, by = 0;
        for (double s = 0.90; s <= 1.101; s += 0.01) {
            for (int dy = -24; dy <= 24; dy += 4) {
                for (int dx = -24; dx <= 24; dx += 4) {
                    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
                    long n = 0;
                    for (int y = h2 / 4; y < h2 * 3 / 4; y += 3) {
                        for (int x = w2 / 4; x < w2 * 3 / 4; x += 3) {
                            const int ox = static_cast<int>(std::lround((x - w2 / 2.0) * s + w2 / 2.0)) + dx;
                            const int oy = static_cast<int>(std::lround((y - h2 / 2.0) * s + h2 / 2.0)) + dy;
                            if (ox < 0 || oy < 0 || ox >= w2 || oy >= h2) continue;
                            const double va = ours.y[static_cast<size_t>(oy) * w2 + ox], vb = isp.y[static_cast<size_t>(y) * w2 + x];
                            sa += va; sb += vb; saa += va * va; sbb += vb * vb; sab += va * vb;
                            ++n;
                        }
                    }
                    const double cov = sab / n - sa / n * sb / n;
                    const double r = cov / std::sqrt((saa / n - sa / n * sa / n) * (sbb / n - sb / n * sb / n));
                    if (r > best) {
                        best = r;
                        bs = s;
                        bx = dx;
                        by = dy;
                    }
                }
            }
        }
        printf("framing: best luma correlation %.3f at scale %.2f, shift %+d %+d (1.00, 0 0: same framing)\n", best,
               bs, bx, by);
    }
    printf("tile differences (ours - isp), 8x6: dY / dCb / dCr\n");
    double absCb = 0, absCr = 0;
    for (int ty = 0; ty < 6; ++ty) {
        for (int tx = 0; tx < 8; ++tx) {
            double s[6] = {};
            long n = 0;
            for (int y = ty * h2 / 6; y < (ty + 1) * h2 / 6; ++y) {
                for (int x = tx * w2 / 8; x < (tx + 1) * w2 / 8; ++x) {
                    const size_t i = static_cast<size_t>(y) * w2 + x;
                    s[0] += ours.y[i]; s[1] += ours.cb[i]; s[2] += ours.cr[i];
                    s[3] += isp.y[i]; s[4] += isp.cb[i]; s[5] += isp.cr[i];
                    ++n;
                }
            }
            const double dy = (s[0] - s[3]) / n, dcb = (s[1] - s[4]) / n, dcr = (s[2] - s[5]) / n;
            absCb += std::fabs(dcb);
            absCr += std::fabs(dcr);
            printf(" %+4.0f/%+3.0f/%+3.0f", dy, dcb, dcr);
        }
        printf("\n");
    }
    printf("mean tile |dCb| %.1f, |dCr| %.1f\n", absCb / 48, absCr / 48);
    const std::vector<float> qa = quantiles(ours.y), qb = quantiles(isp.y);
    printf("luma percentiles 5/25/50/75/95: ours %.0f %.0f %.0f %.0f %.0f | isp %.0f %.0f %.0f %.0f %.0f\n", qa[13],
           qa[64], qa[128], qa[192], qa[243], qb[13], qb[64], qb[128], qb[192], qb[243]);
    // Tone: our output level o (through sRGB) should become the ISP level at the same quantile.
    auto mapLevel = [&](float o) {
        if (o <= qa[0]) return qb[0] * (qa[0] > 0 ? o / qa[0] : 1.0f);
        for (int i = 1; i < 256; ++i) {
            if (o <= qa[i]) {
                const float f = qa[i] > qa[i - 1] ? (o - qa[i - 1]) / (qa[i] - qa[i - 1]) : 1.0f;
                return qb[i - 1] + f * (qb[i] - qb[i - 1]);
            }
        }
        return qb[255] + (o - qa[255]) * (255 - qb[255]) / std::max(1.0f, 255 - qa[255]);
    };
    printf("tone 64");
    float last = 0;
    for (int i = 0; i < 64; ++i) {
        const double v = i / 63.0;
        const double s = v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
        last = std::max(last, mapLevel(static_cast<float>(s * 255)) / 255);  // kept monotonic
        printf(" %.4f", std::min(last, 1.0f));
    }
    printf("\n");
    const std::string dir = argv[7];
    if (!writeBmp(dir + "/ours.bmp", ours) || !writeBmp(dir + "/isp.bmp", isp)) return 1;
    printf("pictures: %s/ours.bmp %s/isp.bmp\n", dir.c_str(), dir.c_str());
    return 0;
}
