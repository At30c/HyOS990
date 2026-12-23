// HyOS990: device test of the GPU MFNR (plugins/hwproc/mfnr_cl.cpp) against the CPU (mfnr.cpp) on a
// synthetic burst (tests/mfnr_burst.h): both merges must give the same bytes, with both heavy steps on
// the GPU; prints the best time of each over a few runs. Usage: hyos_mfnr [WIDTH HEIGHT [FRAMES [RUNS]]]
// (default 4032 3024 6 3). By At30c, GPL-3.0-or-later.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "../plugins/hwproc/mfnr.h"
#include "mfnr_burst.h"

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    const int w = argc > 2 ? atoi(argv[1]) : 4032, h = argc > 2 ? atoi(argv[2]) : 3024;
    const int frames = argc > 3 ? atoi(argv[3]) : 6, runs = argc > 4 ? atoi(argv[4]) : 3;
    if (w < 256 || h < 256 || (w & 1) || (h & 1) || frames < 2 || frames > hyos::mfnr::kMaxFrames || runs < 1) {
        std::printf("usage: hyos_mfnr [WIDTH HEIGHT [FRAMES [RUNS]]] (even sizes >= 256, 2..16 frames)\n");
        return 2;
    }
    const char* error = nullptr;
    auto gpu = hyos::mfnr::createOpenCl(&error);
    if (!gpu) {
        std::printf("FAIL: no OpenCL accelerator: %s\n", error ? error : "?");
        return 1;
    }
    std::printf("accelerator: %s; burst %dx%d, %d frames\n", gpu->name(), w, h, frames);
    auto burst = hyos::mfnrtest::burst(w, h, frames, 5);
    std::vector<hyos::mfnr::Image> images;
    for (auto& f : burst) images.push_back(f.im);
    hyos::mfnrtest::Frame cpuOut(w, h, 64), gpuOut(w, h, 64);
    hyos::mfnr::Stats cpu, accel;
    double cpuMs = 1e9, gpuMs = 1e9;
    bool ok = true;
    for (int r = 0; r < runs; ++r) {
        ok = hyos::mfnr::merge(images, cpuOut.im, &cpu, 8) && ok;
        cpuMs = std::min(cpuMs, cpu.milliseconds);
        ok = hyos::mfnr::merge(images, gpuOut.im, &accel, 8, gpu.get()) && ok;
        gpuMs = std::min(gpuMs, accel.milliseconds);
    }
    const uint64_t bad = hyos::mfnrtest::differences(cpuOut.im, gpuOut.im);
    std::printf("CPU (8 threads): %.0f ms; with the GPU: %.0f ms (alignment on the GPU: %s, merge on the GPU: %s)\n",
                cpuMs, gpuMs, accel.acceleratedAlign ? "yes" : "no", accel.acceleratedMerge ? "yes" : "no");
    std::printf("reference CPU %d, GPU %d; %llu bytes differ\n", cpu.reference, accel.reference,
                static_cast<unsigned long long>(bad));
    ok = ok && bad == 0 && accel.acceleratedAlign && accel.acceleratedMerge && cpu.reference == accel.reference;
    std::printf("%s\n", ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}
