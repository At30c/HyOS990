// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame RAW16 super resolution for the MIVI hwproc plugin (plugins/hwproc), our
// replacement of rodin's ArcSoft RAW SR node (RawSrInstance, com.xiaomi.plugin.arcsoftsr), which
// sits in the multi-camera graph and whose GPU kernels do not compute on the Mali-G77
// (docs/micam-raw-plugins.md). The idea follows B. Wronski et al., "Handheld Multi-Frame
// Super-Resolution", ACM TOG 38(4), SIGGRAPH 2019: hand tremor moves every frame of a burst by a
// fraction of a pixel, so the Bayer samples of all the frames, put back where they belong in the
// reference frame, sample the scene more densely than one frame does. Ours is a simpler
// implementation of that idea, not Google's code:
//   1. Alignment of every frame to the sharpest one: tiles of 32x32 pixels on a quad-sum guide,
//      block matching on a pyramid, then Lucas-Kanade for the sub-pixel part.
//   2. Robustness: per 2x2 quad and frame, a weight that falls when the aligned frame differs from
//      the reference beyond the noise and the local contrast (motion, failed alignment).
//   3. Kernel regression: every output pixel, mapped into each frame through the flow, gathers the
//      samples of its own colour in a 4x4 window with a Gaussian weight of their distance.
// The output is the crop of the reference frame at the output size, as a Bayer mosaic with the
// input's colour filter phase, already balanced (black level, lens shading, white balance, clipped
// at 1) and scaled to out.white with black 0: the Raw2Yuv development then only applies the colour
// matrix, the tone and the YUV conversion. With a single frame it is a plain crop and resample.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

#include <vector>

namespace hyos::rawsr {

// One RAW16 frame: one sample per 16-bit word, stride in samples.
struct Raw {
    const uint16_t* data = nullptr;
    int width = 0, height = 0, stride = 0;
};

// A rectangle in RAW pixels.
struct Rect {
    int x = 0, y = 0, width = 0, height = 0;
};

// How a sample becomes a linear scene value, as the first step of raw2yuv: (v - black[c]) /
// (white - black[c]) x shading(x, y, c) x gains[c], clipped to [0, 1]. Per-channel arrays in the
// Android order [R, Geven, Godd, B]; the shading map spans the whole frame (lscWidth x lscHeight
// points, 4 gains each); lsc null: none.
struct Balance {
    int cfa = 1;  // 0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR
    float black[4] = {0, 0, 0, 0};
    float white = 1023.0f;
    float gains[4] = {1, 1, 1, 1};
    int lscWidth = 0, lscHeight = 0;
    const float* lsc = nullptr;
};

// The output mosaic: width x height samples (both even), stride in samples, values 0..white.
struct Output {
    uint16_t* data = nullptr;
    int width = 0, height = 0, stride = 0;
    float white = 16383.0f;
};

constexpr int kMaxFrames = 12;
// Frames whose mean level is off the burst's median frame by more than this are left out.
constexpr double kExposureTolerance = 1.35;

struct Stats {
    int frames = 0;      // frames given
    int used = 0;        // frames merged
    int reference = 0;   // index of the reference frame
    double zoom = 1;     // output width / crop width
    double noise = 0;    // guide noise (robust sigma, on the square-root guide of 0..255)
    int phases = 0;      // distinct sub-pixel phases of the frames (0.5-pixel cells of the Bayer period)
    double sharpness[kMaxFrames] = {};
    double shiftX[kMaxFrames] = {}, shiftY[kMaxFrames] = {};  // median shift to the reference, pixels
    double offTiles[kMaxFrames] = {};  // share of tiles more than 0.5 pixel off that median (motion, parallax)
    double meanWeight[kMaxFrames] = {};                       // mean robustness weight in the crop
    double alignMilliseconds = 0, mergeMilliseconds = 0, milliseconds = 0;
};

// Super resolution of `crop` (clamped into the frames; empty: the whole frame) of the burst into
// `out`. false when the frames do not match or the output is unusable (out untouched).
bool superResolve(const std::vector<Raw>& frames, const Balance& balance, Rect crop, const Output& out,
                  Stats* stats, int threads);

}  // namespace hyos::rawsr
