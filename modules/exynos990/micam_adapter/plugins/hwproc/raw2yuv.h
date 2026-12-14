// HyOS990: RAW to YUV development for the MIVI RAW plugins (docs/micam-raw2yuv.md).
// The Samsung HAL hands out RAW16 Bayer frames; the MediaTek ISP that develops them on rodin
// (hwproc Raw2Yuv nodes) does not exist here, so this step is ours. One interface, several
// backends: the CPU reference (host tests, fallback) and OpenCL on the Mali GPU; the Exynos ISP
// later (owner decision, 08/12/2026). Every backend runs the same math:
//   black/white -> lens shading -> white balance (clip at 1) -> Malvar-He-Cutler demosaic ->
//   colour matrix -> local tone gain -> tone curve -> full-range BT.601 YUV 4:2:0 (NV21 or NV12).
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace hyos::raw2yuv {

// One RAW16 frame: one sample per 16-bit word, little-endian, stride in samples.
struct RawImage {
    const uint16_t* data = nullptr;
    int width = 0, height = 0, stride = 0;
};

// The YUV 4:2:0 output: a luma plane and an interleaved chroma plane (half height).
struct YuvImage {
    uint8_t* y = nullptr;
    uint8_t* uv = nullptr;
    int width = 0, height = 0, yStride = 0, uvStride = 0;
    bool vu = true;  // NV21 (V first); false: NV12
};

// The development of one frame, from the frame's result metadata and our calibration. The
// per-channel arrays are in the Android order [R, Geven, Godd, B] (Geven: the green of the even
// rows of the colour filter pattern).
struct Params {
    int cfa = 1;                       // android.sensor.info.colorFilterArrangement (0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR)
    float black[4] = {0, 0, 0, 0};     // android.sensor.dynamicBlackLevel
    float white = 1023.0f;             // android.sensor.info.whiteLevel
    float gains[4] = {1, 1, 1, 1};     // android.colorCorrection.gains
    float ccm[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};  // android.colorCorrection.transform, row-major
    // android.statistics.lensShadingMap: lscWidth x lscHeight points over the whole frame, 4
    // gains per point. Empty: no shading correction.
    int lscWidth = 0, lscHeight = 0;
    std::vector<float> lsc;
    // Tone curve: uniform samples over linear [0, 1] to output [0, 1]. Empty: the sRGB curve.
    std::vector<float> tone;
    // Local tone map (localToneMap below): gainWidth x gainHeight linear gains over the whole frame,
    // laid out like the shading map. Sampled bilinearly at the centre of each 2x2 block and
    // multiplied into the colour after the matrix, before the tone curve. Empty: none.
    int gainWidth = 0, gainHeight = 0;
    std::vector<float> gain;
};

// The sRGB transfer curve sampled at `points` points (the default tone curve).
std::vector<float> srgbCurve(int points);

// Local tone mapping for a high dynamic range frame (localtone.cpp). A luminance grid (one point
// per `cell` pixels) in log2, smoothed by a self-guided filter (K. He, J. Sun, X. Tang, "Guided
// Image Filtering", ECCV 2010) so strong edges keep their step and no wide halo follows them. Every
// area more than `keepStops` below the bright end (99th percentile) gets its distance beyond that
// compressed by `compression` (0: none, 1: flat), with the gain capped at `maxStops`. A frame
// whose range is within keepStops gets no gain. Fills params->gain/gainWidth/gainHeight.
struct LocalTone {
    int cell = 32;
    float compression = 0.6f;
    float keepStops = 1.5f;
    float maxStops = 3.0f;
};
struct LocalToneStats {
    double meanBefore = 0, meanAfter = 0;  // mean linear luminance of the grid, without and with the gain
    double rangeStops = 0;                 // 99th - 1st percentile of the smoothed log luminance
    double maxGain = 1;
};
bool localToneMap(const RawImage& raw, Params* params, const LocalTone& options, LocalToneStats* stats);
// The gain at pixel (x, y) of a width x height frame (1 without a map). Shared by the backends'
// reference and the tests.
float gainAt(const Params& p, int width, int height, float x, float y);

// The colour of a CFA position as an index into the [R, Geven, Godd, B] arrays.
inline int channelOf(int cfa, int x, int y) {
    static const int8_t kColour[4][4] = {
            {0, 1, 2, 3},  // RGGB: R G / G B
            {1, 0, 3, 2},  // GRBG: G R / B G
            {1, 3, 0, 2},  // GBRG: G B / R G
            {3, 1, 2, 0},  // BGGR: B G / G R
    };
    return kColour[cfa & 3][((y & 1) << 1) | (x & 1)];
}

class Raw2Yuv {
public:
    virtual ~Raw2Yuv() = default;
    virtual const char* name() const = 0;
    // Develops `raw` into `out` (same width and height, both even). false on failure.
    virtual bool develop(const RawImage& raw, const Params& params, const YuvImage& out) = 0;
};

// The CPU reference, on `threads` threads.
std::unique_ptr<Raw2Yuv> createCpu(int threads);
// OpenCL on the GPU (the vendor libOpenCL.so, loaded at run time). nullptr when there is no
// usable OpenCL device; *error then says why.
std::unique_ptr<Raw2Yuv> createOpenCl(const char** error);

}  // namespace hyos::raw2yuv
