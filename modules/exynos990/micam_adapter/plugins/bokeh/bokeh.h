// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: depth-of-field rendering for the rear portrait mode, our replacement of rodin's capture
// bokeh node (CapbokehInstance, com.xiaomi.plugin.capbokeh), whose libraries run on the MediaTek
// APU and do not port (docs/camera-hyperos.md, Plugins). Where the depth comes from (the S20+ ToF
// camera, stereo, a segmentation model) is a separate step: this file only renders a photo as a
// wider aperture would have taken it, from the photo and a depth map registered to it.
//
// Thin lens model: a point at distance d, with the lens focused at d_f, is spread over a disc
// (the circle of confusion) whose diameter on the sensor is proportional to
// f^2 / N * |1/d_f - 1/d|. In inverse depth n = 1/d (what a ToF or stereo map gives with the
// least error far away) that is linear: radius = K / N * |n - n_f|. Points nearer than the focus
// get a negative (foreground) radius, farther ones a positive (background) radius.
//
// Rendering (CPU reference; the same math is meant for the GPU later):
//   1. The photo in linear light at a reduced scale s (the blur is low-frequency; s keeps the
//      largest radius within a fixed gather window), with a highlight boost so that clipped light
//      sources spread into bright discs as they do through a real lens.
//   2. Scatter-as-gather over a disc: every pixel collects the samples whose own circle covers it,
//      each weighted by the inverse of its circle's area (so energy is conserved). A sample
//      farther than the receiving pixel (background) may only reach it inside the receiver's own
//      circle, so the background does not bleed over an in-focus subject, while a blurred
//      foreground spreads over everything behind it.
//   3. The blurred layer, brought back to full size, is blended with the sharp photo by the full
//      resolution circle size: in-focus pixels keep the original detail.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::bokeh {

// A YUV 4:2:0 frame, full-range BT.601: a luma plane and an interleaved chroma plane (half height).
struct Yuv {
    uint8_t* y = nullptr;
    uint8_t* uv = nullptr;
    int width = 0, height = 0, yStride = 0, uvStride = 0;
    bool vu = false;  // NV21 (V first); false: NV12
};

// Inverse depth (1/metres) over the whole frame, any size (sampled bilinearly); 0 marks a pixel
// without a measurement, which is kept in focus.
struct Depth {
    const float* data = nullptr;
    int width = 0, height = 0, stride = 0;
};

struct Params {
    float fNumber = 2.0f;               // the simulated aperture (the app's 1.0 .. 16)
    float focusX = 0.5f, focusY = 0.5f;  // focus point, fractions of the frame
    float focusInverseDepth = 0;        // > 0: use it instead of reading the map at the focus point
    // Circle radius, as a fraction of the frame width, for a unit inverse-depth step at f/1
    // (subject at 1 m, background at infinity). The phone's 5.4 mm f/1.8 lens alone gives about
    // a hundredth of that; this is the look of a full-frame portrait lens.
    float strength = 0.04f;
    float maxRadius = 0.03f;            // radius cap, fraction of the frame width
    float highlightBoost = 3.0f;        // extra gain for clipped highlights before the blur
    int threads = 8;
};

struct Stats {
    float focusInverseDepth = 0;  // the focus actually used
    float maxRadiusPixels = 0;    // the largest circle radius in the frame, full-size pixels
    int scale = 1;                // reduction of the blurred layer
    double milliseconds = 0;
};

// Renders `in` into `out` (same size; may be the same frame). false on bad arguments or when there
// is no valid depth at the focus point and no focusInverseDepth.
bool render(const Yuv& in, const Depth& depth, const Params& params, const Yuv& out, Stats* stats);

}  // namespace hyos::bokeh
