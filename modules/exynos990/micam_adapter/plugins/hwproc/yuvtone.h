// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: the tone of the YUV HDR photo (plugins/hwproc). With the app's HDR on, camera 20 takes
// its multi-frame YUV burst underexposed ("hdr ... yuv" in the adapter: the highlights keep their
// detail, 23/12/2026), our MFNR merges it (less noise in the shadows) and this gives the light back:
// the gain the frames lack, through a curve with a soft shoulder (the highlights roll off instead of
// clipping), applied per region from an edge-preserving base layer so the local contrast stays (the
// base/detail split of F. Durand and J. Dorsey, "Fast Bilateral Filtering for the Display of
// High-Dynamic-Range Images", SIGGRAPH 2002, with the guided filter of K. He, J. Sun and X. Tang,
// "Guided Image Filtering", ECCV 2010, as in localtone.cpp). The idea of an underexposed burst merged
// and then tone mapped follows S. W. Hasinoff et al., "Burst photography for high dynamic range and
// low-light imaging on mobile cameras" (HDR+), ACM TOG 35(6), 2016; this is our own simpler version.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::yuvtone {

struct Frame {
    uint8_t* y = nullptr;   // luma
    uint8_t* uv = nullptr;  // interleaved chroma (either order), height/2 rows
    int width = 0, height = 0;
    int stride = 0, uvStride = 0;
};

struct Options {
    float gain = 1.0f;  // the light the frame lacks (linear), > 1
    int cell = 32;      // base layer grid cell, in pixels
};

struct Stats {
    double meanBefore = 0, meanAfter = 0;  // mean luma (0..255)
    double maxGain = 1, minGain = 1;       // over the grid, linear
    double milliseconds = 0;
};

// The curve of the base layer: linear value v (0..1, the frame's) to its output, with slope `gain`
// at 0 and 1 at 1 (v * gain / (1 + (gain - 1) * v)).
float shoulder(float v, float gain);

// Gives `gain` back to the frame in place, as described above. False when the frame is too small
// (under 4 cells a side) or the gain is not above 1.
bool apply(const Frame& f, const Options& options, Stats* stats, int threads);

}  // namespace hyos::yuvtone
