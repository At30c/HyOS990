// HyOS990: host tool for the RAW calibration of the Samsung camera HAL RAW16 (docs/micam-raw-plugins.md).
// Reads frames written by hyos_micam_probe --raw 1 --rawcount 2 --dump (little-endian 16-bit, no
// padding) and prints:
//   dark  W H WHITE CFA A.raw16 [B.raw16]
//       per CFA position: mean and standard deviation (black residual and dark noise); with B also
//       the temporal noise from (A - B) / sqrt(2).
//   flat  W H WHITE CFA GW GH A.raw16 B.raw16
//       a flat field (an evenly lit white surface filling the view): the lens shading map on a
//       GW x GH grid of sample points in the android.statistics.lensShadingMap layout (per point
//       R, G even row, G odd row, B; gain >= 1, each channel 1 at its brightest point), and the
//       noise profile: variance = S * signal + O fitted over the blocks of all four channels
//       (signal and variance normalized to WHITE, as android.sensor.noiseProfile).
// CFA: the android.sensor.info.colorFilterArrangement value (0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR).
// Build: cc -O2 -o raw_calibrate raw_calibrate.c -lm. By At30c, GPL-3.0-or-later.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint16_t* readFrame(const char* path, long w, long h) {
    FILE* f = fopen(path, "rb");
    if (f == NULL) {
        perror(path);
        exit(1);
    }
    uint16_t* px = malloc((size_t)w * h * 2);
    if (px == NULL || fread(px, 2, (size_t)w * h, f) != (size_t)w * h) {
        fprintf(stderr, "%s: short file\n", path);
        exit(1);
    }
    fclose(f);
    return px;
}

// Colour of a CFA position (0 = top left, 1 = top right, 2 = bottom left, 3 = bottom right):
// 0 R, 1 G on the even row, 2 G on the odd row, 3 B.
static int colourOf(int cfa, int pos) {
    static const int k[4][4] = {
            {0, 1, 2, 3},  // RGGB
            {1, 0, 3, 2},  // GRBG
            {2, 3, 0, 1},  // GBRG
            {3, 2, 1, 0},  // BGGR
    };
    return k[cfa & 3][pos];
}

static const char* const kColour[4] = {"R", "Geven", "Godd", "B"};

static int dark(long w, long h, double white, int cfa, const char* a, const char* b) {
    uint16_t* pa = readFrame(a, w, h);
    uint16_t* pb = b != NULL ? readFrame(b, w, h) : NULL;
    double sum[4] = {0}, sq[4] = {0}, dsq[4] = {0};
    long n[4] = {0}, zero[4] = {0};
    for (long y = 0; y < h; ++y) {
        for (long x = 0; x < w; ++x) {
            const int c = colourOf(cfa, (int)((y & 1) * 2 + (x & 1)));
            const double v = pa[y * w + x];
            sum[c] += v;
            sq[c] += v * v;
            zero[c] += pa[y * w + x] == 0;
            if (pb != NULL) {
                const double d = v - pb[y * w + x];
                dsq[c] += d * d;
            }
            ++n[c];
        }
    }
    printf("dark frame %s (white %.0f)\n", a, white);
    for (int c = 0; c < 4; ++c) {
        const double mean = sum[c] / n[c];
        const double sd = sqrt(sq[c] / n[c] - mean * mean);
        printf("  %-5s mean %.3f sd %.3f zero %.1f%%", kColour[c], mean, sd, 100.0 * zero[c] / n[c]);
        if (pb != NULL) printf(" temporal sd %.3f", sqrt(dsq[c] / n[c] / 2));
        printf("\n");
    }
    free(pa);
    free(pb);
    return 0;
}

static int flat(long w, long h, double white, int cfa, int gw, int gh, const char* a, const char* b) {
    uint16_t* pa = readFrame(a, w, h);
    uint16_t* pb = readFrame(b, w, h);
    // Lens shading: mean of each colour in a window around each grid sample point.
    const long cw = w / 2, ch = h / 2;  // CFA cells
    const long rx = cw / (gw - 1) / 2, ry = ch / (gh - 1) / 2;
    double* map = calloc((size_t)gw * gh * 4, sizeof(double));
    double peak[4] = {0};
    long clipped = 0, total = 0;
    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx) {
            const long cx = (cw - 1) * gx / (gw - 1), cy = (ch - 1) * gy / (gh - 1);
            double s[4] = {0};
            long cnt = 0;
            for (long y = cy - ry; y <= cy + ry; ++y) {
                if (y < 0 || y >= ch) continue;
                for (long x = cx - rx; x <= cx + rx; ++x) {
                    if (x < 0 || x >= cw) continue;
                    for (int pos = 0; pos < 4; ++pos) {
                        const long i = (2 * y + pos / 2) * w + 2 * x + pos % 2;
                        const double v = (pa[i] + (double)pb[i]) / 2;
                        s[colourOf(cfa, pos)] += v;
                        clipped += pa[i] >= white;
                        ++total;
                    }
                    ++cnt;
                }
            }
            for (int c = 0; c < 4; ++c) {
                const double m = s[c] / cnt;
                map[(gy * gw + gx) * 4 + c] = m;
                if (m > peak[c]) peak[c] = m;
            }
        }
    }
    printf("flat field %s + %s: grid %dx%d, peaks R %.1f Ge %.1f Go %.1f B %.1f, clipped %.2f%%\n", a, b, gw,
           gh, peak[0], peak[1], peak[2], peak[3], 100.0 * clipped / total);
    double worst = 1.0;
    for (int i = 0; i < gw * gh * 4; ++i) {
        map[i] = map[i] > 0 ? peak[i % 4] / map[i] : 1.0;
        if (map[i] > worst) worst = map[i];
    }
    printf("  largest gain %.2f; centre point gains", worst);
    const int centre = ((gh / 2) * gw + gw / 2) * 4;
    for (int c = 0; c < 4; ++c) printf(" %.3f", map[centre + c]);
    printf("\nlensShadingMap %d %d", gw, gh);
    for (int i = 0; i < gw * gh * 4; ++i) printf(" %.3f", map[i]);
    printf("\n");
    // Noise: 64x48 blocks; per block and colour the mean of (A + B) / 2 and the variance of
    // (A - B) / sqrt(2); least squares of variance against mean, blocks clear of black and clipping.
    const int bx = 64, by = 48;
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    long nb = 0;
    for (int ky = 0; ky < by; ++ky) {
        for (int kx = 0; kx < bx; ++kx) {
            double s[4] = {0}, d[4] = {0}, dd[4] = {0};
            long cnt = 0;
            for (long y = ch * ky / by; y < ch * (ky + 1) / by; ++y) {
                for (long x = cw * kx / bx; x < cw * (kx + 1) / bx; ++x) {
                    for (int pos = 0; pos < 4; ++pos) {
                        const long i = (2 * y + pos / 2) * w + 2 * x + pos % 2;
                        const int c = colourOf(cfa, pos);
                        const double diff = ((double)pa[i] - pb[i]) / sqrt(2.0);
                        s[c] += (pa[i] + (double)pb[i]) / 2;
                        d[c] += diff;
                        dd[c] += diff * diff;
                    }
                    ++cnt;
                }
            }
            for (int c = 0; c < 4; ++c) {
                const double mean = s[c] / cnt / white;
                const double var = (dd[c] / cnt - (d[c] / cnt) * (d[c] / cnt)) / (white * white);
                if (mean < 0.02 || mean > 0.9) continue;
                sx += mean;
                sy += var;
                sxx += mean * mean;
                sxy += mean * var;
                ++nb;
            }
        }
    }
    if (nb > 10) {
        const double slope = (nb * sxy - sx * sy) / (nb * sxx - sx * sx);
        const double offset = (sy - slope * sx) / nb;
        printf("noiseProfile S %.6g O %.6g (%ld blocks, signal %.3f-%.3f of white)\n", slope, offset, nb,
               0.02, 0.9);
    } else {
        printf("noiseProfile: too few usable blocks (%ld)\n", nb);
    }
    free(map);
    free(pa);
    free(pb);
    return 0;
}

// Solves the n x n system m * x = v (Gaussian elimination with partial pivoting).
static int solve(int n, double m[][8], double* v, double* x) {
    for (int c = 0; c < n; ++c) {
        int p = c;
        for (int r = c + 1; r < n; ++r)
            if (fabs(m[r][c]) > fabs(m[p][c])) p = r;
        if (fabs(m[p][c]) < 1e-15) return -1;
        for (int k = 0; k < n; ++k) {
            const double t = m[c][k];
            m[c][k] = m[p][k];
            m[p][k] = t;
        }
        const double t = v[c];
        v[c] = v[p];
        v[p] = t;
        for (int r = c + 1; r < n; ++r) {
            const double f = m[r][c] / m[c][c];
            for (int k = c; k < n; ++k) m[r][k] -= f * m[c][k];
            v[r] -= f * v[c];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double s = v[r];
        for (int k = r + 1; k < n; ++k) s -= m[r][k] * x[k];
        x[r] = s / m[r][r];
    }
    return 0;
}

// flatfit: the same frames as flat, but the lens shading is separated from an uneven light. Per
// colour, over 64x48 blocks: log(mean) = a + b*x + c*y + p1*r^2 + p2*r^4 + p3*r^6 (x, y from the
// frame centre in units of half the width, r^2 = x^2 + y^2). The plane b, c is the light's slope
// across the paper; the radial part is the lens. The map keeps only the radial part.
static int flatfit(long w, long h, double white, int cfa, int gw, int gh, const char* a, const char* b) {
    uint16_t* pa = readFrame(a, w, h);
    uint16_t* pb = readFrame(b, w, h);
    const long cw = w / 2, ch = h / 2;
    const int bx = 64, by = 48;
    const double half = cw / 2.0;
    double coef[4][6];
    for (int c = 0; c < 4; ++c) {
        double m[8][8] = {{0}}, v[8] = {0};
        double rows[64 * 48][7];
        int nrows = 0;
        for (int ky = 0; ky < by; ++ky) {
            for (int kx = 0; kx < bx; ++kx) {
                double s = 0;
                long cnt = 0;
                for (long y = ch * ky / by; y < ch * (ky + 1) / by; ++y) {
                    for (long x = cw * kx / bx; x < cw * (kx + 1) / bx; ++x) {
                        for (int pos = 0; pos < 4; ++pos) {
                            if (colourOf(cfa, pos) != c) continue;
                            const long i = (2 * y + pos / 2) * w + 2 * x + pos % 2;
                            s += (pa[i] + (double)pb[i]) / 2;
                            ++cnt;
                        }
                    }
                }
                const double mean = s / cnt;
                if (mean < 0.01 * white || mean > 0.95 * white) continue;
                const double x = ((kx + 0.5) * cw / bx - cw / 2.0) / half;
                const double y = ((ky + 0.5) * ch / by - ch / 2.0) / half;
                const double r2 = x * x + y * y;
                const double f[6] = {1, x, y, r2, r2 * r2, r2 * r2 * r2};
                for (int i = 0; i < 6; ++i) {
                    for (int j = 0; j < 6; ++j) m[i][j] += f[i] * f[j];
                    v[i] += f[i] * log(mean);
                    rows[nrows][i] = f[i];
                }
                rows[nrows][6] = log(mean);
                ++nrows;
            }
        }
        if (solve(6, m, v, coef[c]) != 0) {
            fprintf(stderr, "fit failed\n");
            return 1;
        }
        double rss = 0, rssRadial = 0;
        for (int k = 0; k < nrows; ++k) {
            double p = 0;
            for (int i = 0; i < 6; ++i) p += coef[c][i] * rows[k][i];
            rss += (rows[k][6] - p) * (rows[k][6] - p);
            (void)rssRadial;
        }
        printf("  %-5s plane x %+.3f y %+.3f (light), radial %+.4f %+.4f %+.4f, residual %.2f%% rms (%d blocks)\n",
               kColour[c], coef[c][1], coef[c][2], coef[c][3], coef[c][4], coef[c][5],
               100 * sqrt(rss / nrows), nrows);
    }
    // Map: radial gain at each grid sample point, 1 at the centre (the radial part decreases).
    printf("lensShadingMap %d %d", gw, gh);
    double worst = 1;
    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx) {
            const double x = ((cw - 1) * (double)gx / (gw - 1) - cw / 2.0) / half;
            const double y = ((ch - 1) * (double)gy / (gh - 1) - ch / 2.0) / half;
            const double r2 = x * x + y * y;
            for (int c = 0; c < 4; ++c) {
                double g = exp(-(coef[c][3] * r2 + coef[c][4] * r2 * r2 + coef[c][5] * r2 * r2 * r2));
                if (g < 1) g = 1;
                if (g > worst) worst = g;
                printf(" %.3f", g);
            }
        }
    }
    printf("\nlargest gain %.2f\n", worst);
    free(pa);
    free(pb);
    return 0;
}

int main(int argc, char** argv) {
    if (argc == 10 && !strcmp(argv[1], "flatfit")) {
        const int gw = atoi(argv[6]), gh = atoi(argv[7]);
        if (gw < 2 || gh < 2) return 2;
        return flatfit(atol(argv[2]), atol(argv[3]), atof(argv[4]), atoi(argv[5]), gw, gh, argv[8], argv[9]);
    }
    if (argc >= 7 && !strcmp(argv[1], "dark")) {
        return dark(atol(argv[2]), atol(argv[3]), atof(argv[4]), atoi(argv[5]), argv[6],
                    argc >= 8 ? argv[7] : NULL);
    }
    if (argc == 10 && !strcmp(argv[1], "flat")) {
        const int gw = atoi(argv[6]), gh = atoi(argv[7]);
        if (gw < 2 || gh < 2) return 2;
        return flat(atol(argv[2]), atol(argv[3]), atof(argv[4]), atoi(argv[5]), gw, gh, argv[8], argv[9]);
    }
    fprintf(stderr,
            "usage: %s dark W H WHITE CFA A.raw16 [B.raw16]\n"
            "       %s flat W H WHITE CFA GW GH A.raw16 B.raw16\n",
            argv[0], argv[0]);
    return 2;
}
