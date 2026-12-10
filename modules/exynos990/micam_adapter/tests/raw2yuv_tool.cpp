// HyOS990: device test of the RAW to YUV development (plugins/hwproc/raw2yuv.h): develops a
// RAW16 frame on the GPU (OpenCL) and on the CPU, compares both and times them. Test kit only.
//   hyos_raw2yuv RAW16 PARAMS OUT [RUNS]
// PARAMS is a text file, one key per line (docs/micam-raw2yuv.md):
//   size W H | cfa N | white V | black B0 B1 B2 B3 | gains R Ge Go B | ccm 9 values |
//   lsc GW GH values (GW*GH*4) | tone N values
// Writes OUT.nv21 (GPU) and OUT-cpu.nv21. By At30c, GPL-3.0-or-later.
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../plugins/hwproc/raw2yuv.h"

using namespace hyos::raw2yuv;

namespace {

bool readParams(const char* path, int* w, int* h, Params* p) {
    std::ifstream in(path);
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string key;
        if (!(s >> key) || key[0] == '#') continue;
        if (key == "size") {
            s >> *w >> *h;
        } else if (key == "cfa") {
            s >> p->cfa;
        } else if (key == "white") {
            s >> p->white;
        } else if (key == "black") {
            for (float& v : p->black) s >> v;
        } else if (key == "gains") {
            for (float& v : p->gains) s >> v;
        } else if (key == "ccm") {
            for (float& v : p->ccm) s >> v;
        } else if (key == "lsc") {
            s >> p->lscWidth >> p->lscHeight;
            p->lsc.resize(static_cast<size_t>(p->lscWidth) * p->lscHeight * 4);
            for (float& v : p->lsc) s >> v;
        } else if (key == "tone") {
            int n = 0;
            s >> n;
            p->tone.resize(n);
            for (float& v : p->tone) s >> v;
        } else {
            fprintf(stderr, "unknown key %s\n", key.c_str());
            return false;
        }
        if (s.fail()) {
            fprintf(stderr, "bad line: %s\n", key.c_str());
            return false;
        }
    }
    return *w > 0 && *h > 0;
}

bool writeFile(const std::string& path, const std::vector<uint8_t>& y, const std::vector<uint8_t>& uv) {
    FILE* f = fopen(path.c_str(), "we");
    if (f == nullptr) return false;
    const bool ok = fwrite(y.data(), 1, y.size(), f) == y.size() && fwrite(uv.data(), 1, uv.size(), f) == uv.size();
    return fclose(f) == 0 && ok;
}

double msSince(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        fprintf(stderr, "usage: %s RAW16 PARAMS OUT [RUNS]\n", argv[0]);
        return 2;
    }
    const int runs = argc > 4 ? std::max(1, atoi(argv[4])) : 5;
    int w = 0, h = 0;
    Params p;
    if (!readParams(argv[2], &w, &h, &p)) return 2;
    std::vector<uint16_t> raw(static_cast<size_t>(w) * h);
    FILE* f = fopen(argv[1], "re");
    if (f == nullptr || fread(raw.data(), 2, raw.size(), f) != raw.size()) {
        fprintf(stderr, "cannot read %zu samples from %s\n", raw.size(), argv[1]);
        return 1;
    }
    fclose(f);
    printf("frame %dx%d, cfa %d, white %.0f, gains %.3f %.3f %.3f %.3f, shading %dx%d, tone %zu points\n", w, h,
           p.cfa, p.white, p.gains[0], p.gains[1], p.gains[2], p.gains[3], p.lscWidth, p.lscHeight, p.tone.size());
    const RawImage in{raw.data(), w, h, w};
    std::vector<uint8_t> gy(static_cast<size_t>(w) * h), guv(gy.size() / 2), cy(gy.size()), cuv(guv.size());

    const char* error = nullptr;
    auto start = std::chrono::steady_clock::now();
    auto gpu = createOpenCl(&error);
    if (gpu == nullptr) {
        printf("FAIL: OpenCL: %s\n", error != nullptr ? error : "?");
        return 1;
    }
    printf("%s: set-up %.1f ms (kernel build)\n", gpu->name(), msSince(start));
    const YuvImage gout{gy.data(), guv.data(), w, h, w, w, true};
    for (int i = 0; i < runs; ++i) {
        start = std::chrono::steady_clock::now();
        if (!gpu->develop(in, p, gout)) {
            printf("FAIL: GPU develop\n");
            return 1;
        }
        printf("  gpu run %d: %.1f ms\n", i + 1, msSince(start));
    }
    auto cpu = createCpu(8);
    const YuvImage cout{cy.data(), cuv.data(), w, h, w, w, true};
    start = std::chrono::steady_clock::now();
    if (!cpu->develop(in, p, cout)) {
        printf("FAIL: CPU develop\n");
        return 1;
    }
    printf("  cpu (8 threads): %.1f ms\n", msSince(start));

    long worst = 0, over1 = 0;
    double sum = 0;
    for (size_t i = 0; i < gy.size(); ++i) {
        const long d = std::labs(static_cast<long>(gy[i]) - cy[i]);
        worst = std::max(worst, d);
        over1 += d > 1;
        sum += d;
    }
    long worstC = 0;
    for (size_t i = 0; i < guv.size(); ++i) worstC = std::max(worstC, std::labs(static_cast<long>(guv[i]) - cuv[i]));
    double mean = 0;
    for (uint8_t v : gy) mean += v;
    printf("gpu vs cpu: luma largest %ld, mean %.4f, %ld over 1; chroma largest %ld; mean luma %.1f\n", worst,
           sum / gy.size(), over1, worstC, mean / gy.size());
    const std::string out = argv[3];
    if (!writeFile(out + ".nv21", gy, guv) || !writeFile(out + "-cpu.nv21", cy, cuv)) {
        printf("FAIL: write %s\n", out.c_str());
        return 1;
    }
    const bool ok = worst <= 2 && worstC <= 2 && over1 * 1000 < static_cast<long>(gy.size());
    printf("%s raw2yuv\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
