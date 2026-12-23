// HyOS990: host test of the GPU MFNR kernels (plugins/hwproc/mfnr_kernels.cl) without a GPU: the
// kernel file is compiled as C++ (the OpenCL qualifiers and work-item functions defined below) and
// driven over its NDRange one work-item at a time, as an mfnr::Accelerator. The merge with that
// accelerator must give the CPU merge's output byte for byte, with the same reference, offsets and
// weights, on frame sizes with and without partial tiles; a refusing accelerator must fall back to
// the CPU. By At30c, GPL-3.0-or-later.
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../plugins/hwproc/mfnr.h"
#include "mfnr_burst.h"

namespace kernels {
typedef unsigned char uchar;
typedef unsigned int uint;
typedef uint64_t ulong;
size_t gid[2];
inline size_t get_global_id(int d) { return gid[d]; }
inline void atomic_add(uint* p, uint v) { *p += v; }
#define __kernel
#define __global
#include "../plugins/hwproc/mfnr_kernels.cl"
#undef __kernel
#undef __global
}  // namespace kernels

namespace {

int failures = 0;

#define CHECK(cond, ...)                              \
    do {                                              \
        const bool passed_ = (cond);                  \
        std::printf("%s: ", passed_ ? "ok" : "FAIL"); \
        std::printf(__VA_ARGS__);                     \
        std::printf("\n");                            \
        if (!passed_) ++failures;                     \
    } while (0)

std::vector<uint8_t> pack(const uint8_t* p, int pitch, int width, int rows) {
    std::vector<uint8_t> out(static_cast<size_t>(width) * rows);
    for (int y = 0; y < rows; ++y) std::memcpy(out.data() + static_cast<size_t>(y) * width, p + static_cast<size_t>(y) * pitch, width);
    return out;
}

class Emulated final : public hyos::mfnr::Accelerator {
public:
    int aligns = 0, merges = 0;
    const char* name() const override { return "emulated kernels"; }

    bool alignTiles(const hyos::mfnr::Image& ref, const hyos::mfnr::Image& frame, int tile, int radius,
                    const std::vector<hyos::mfnr::Offset>& predicted, std::vector<hyos::mfnr::Offset>& aligned) override {
        const int w = ref.width, h = ref.height;
        const int tilesX = (w + tile - 1) / tile, tiles = tilesX * ((h + tile - 1) / tile);
        if (predicted.size() != static_cast<size_t>(tiles)) return false;
        auto a = pack(ref.y, ref.stride, w, h), b = pack(frame.y, frame.stride, w, h);
        std::vector<int> in(2 * static_cast<size_t>(tiles)), out(in.size(), -999);
        for (int t = 0; t < tiles; ++t) {
            in[2 * t] = predicted[t].dx;
            in[2 * t + 1] = predicted[t].dy;
        }
        for (int t = 0; t < tiles + 3; ++t) {  // a few work-items past the end, as a rounded NDRange gives
            kernels::gid[0] = static_cast<size_t>(t);
            kernels::alignTiles(a.data(), b.data(), w, h, tile, radius, tilesX, tiles, in.data(), out.data());
        }
        aligned.resize(tiles);
        for (int t = 0; t < tiles; ++t) aligned[t] = {out[2 * t], out[2 * t + 1]};
        ++aligns;
        return true;
    }

    bool mergeBlocks(const std::vector<hyos::mfnr::Image>& frames, int ref, int tile,
                     const std::vector<std::vector<hyos::mfnr::Offset>>& offsets, const int* t0q, const int* t1q,
                     const hyos::mfnr::Image& out, std::vector<uint64_t>& weights) override {
        const int n = static_cast<int>(frames.size()), w = out.width, h = out.height;
        const int tilesX = (w + tile - 1) / tile, tiles = tilesX * ((h + tile - 1) / tile);
        const size_t plane = static_cast<size_t>(w) * h;
        std::vector<uint8_t> lumas(plane * n), chromas(plane / 2 * n), outY(plane), outUV(plane / 2);
        for (int i = 0; i < n; ++i) {
            auto y = pack(frames[i].y, frames[i].stride, w, h), uv = pack(frames[i].uv, frames[i].uvStride, w, h / 2);
            std::memcpy(lumas.data() + plane * i, y.data(), plane);
            std::memcpy(chromas.data() + plane / 2 * i, uv.data(), plane / 2);
        }
        std::vector<int> offs(2 * static_cast<size_t>(tiles) * n), thresholds(16);
        for (int i = 0; i < n; ++i)
            for (int t = 0; t < tiles; ++t) {
                offs[2 * (static_cast<size_t>(i) * tiles + t)] = offsets[i][t].dx;
                offs[2 * (static_cast<size_t>(i) * tiles + t) + 1] = offsets[i][t].dy;
            }
        for (int b = 0; b < 8; ++b) {
            thresholds[b] = t0q[b];
            thresholds[8 + b] = t1q[b];
        }
        std::vector<kernels::uint> sums(n, 0);
        for (int by = 0; by < h / 2 + 1; ++by)
            for (int tx = 0; tx < tilesX + 1; ++tx) {
                kernels::gid[0] = static_cast<size_t>(tx);
                kernels::gid[1] = static_cast<size_t>(by);
                kernels::mergeBlocks(lumas.data(), chromas.data(), n, ref, w, h, tile, tilesX, offs.data(),
                                     thresholds.data(), outY.data(), outUV.data(), sums.data());
            }
        for (int y = 0; y < h; ++y) std::memcpy(out.y + static_cast<size_t>(y) * out.stride, outY.data() + static_cast<size_t>(y) * w, w);
        for (int y = 0; y < h / 2; ++y)
            std::memcpy(out.uv + static_cast<size_t>(y) * out.uvStride, outUV.data() + static_cast<size_t>(y) * w, w);
        weights.assign(sums.begin(), sums.end());
        ++merges;
        return true;
    }
};

class Refusing final : public hyos::mfnr::Accelerator {
public:
    const char* name() const override { return "refusing"; }
    bool alignTiles(const hyos::mfnr::Image&, const hyos::mfnr::Image&, int, int, const std::vector<hyos::mfnr::Offset>&,
                    std::vector<hyos::mfnr::Offset>&) override {
        return false;
    }
    bool mergeBlocks(const std::vector<hyos::mfnr::Image>&, int, int, const std::vector<std::vector<hyos::mfnr::Offset>>&,
                     const int*, const int*, const hyos::mfnr::Image&, std::vector<uint64_t>&) override {
        return false;
    }
};

void compare(int w, int h, int count) {
    std::printf("-- %dx%d, %d frames\n", w, h, count);
    auto frames = hyos::mfnrtest::burst(w, h, count, 11u + static_cast<unsigned>(w));
    std::vector<hyos::mfnr::Image> images;
    for (auto& f : frames) images.push_back(f.im);
    hyos::mfnrtest::Frame cpuOut(w, h, 64), emuOut(w, h, 16), refOut(w, h, 0);
    hyos::mfnr::Stats cpu, emu, ref;
    Emulated emulated;
    Refusing refusing;
    CHECK(hyos::mfnr::merge(images, cpuOut.im, &cpu, 4), "CPU merge runs (%.0f ms)", cpu.milliseconds);
    CHECK(hyos::mfnr::merge(images, emuOut.im, &emu, 4, &emulated), "merge with the emulated kernels runs");
    CHECK(emu.acceleratedAlign && emu.acceleratedMerge && emulated.aligns == count - 1 && emulated.merges == 1,
          "both heavy steps went to the accelerator (%d aligns, %d merge)", emulated.aligns, emulated.merges);
    const uint64_t bad = hyos::mfnrtest::differences(cpuOut.im, emuOut.im);
    CHECK(bad == 0, "kernel output identical to the CPU (%llu bytes differ)", static_cast<unsigned long long>(bad));
    bool same = cpu.reference == emu.reference;
    double weightGap = 0;
    for (int i = 0; i < count; ++i) {
        same = same && cpu.globalDx[i] == emu.globalDx[i] && cpu.globalDy[i] == emu.globalDy[i];
        weightGap = std::max(weightGap, std::fabs(cpu.meanWeight[i] - emu.meanWeight[i]));
    }
    CHECK(same, "same reference (%d) and global offsets", cpu.reference);
    CHECK(weightGap < 1e-9, "same frame weights (largest gap %.2e)", weightGap);
    CHECK(hyos::mfnr::merge(images, refOut.im, &ref, 4, &refusing) && !ref.acceleratedAlign && !ref.acceleratedMerge &&
              hyos::mfnrtest::differences(cpuOut.im, refOut.im) == 0,
          "a refusing accelerator falls back to the CPU result");
}

}  // namespace

int main() {
    compare(1024, 768, 5);  // whole tiles
    compare(1000, 760, 8);  // partial tiles on the right and at the bottom
    compare(512, 384, 3);
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
}
