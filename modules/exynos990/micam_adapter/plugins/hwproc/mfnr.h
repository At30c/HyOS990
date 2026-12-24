// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame noise reduction for the MIVI hwproc plugin (plugins/hwproc). The
// sharpest frame of a burst becomes the reference (BSS); every other frame is aligned to it tile
// by tile and averaged in, with each 2x2 block weighted by how far it is from the reference
// against the measured noise, so moving things and failed alignments fall back to the reference.
// Works on 8-bit YUV 4:2:0 with interleaved chroma (NV21 or NV12: the chroma order does not
// matter). The two heavy steps (the full-resolution tile alignment and the merge) can run on an
// Accelerator (mfnr_cl.cpp: OpenCL on the Mali GPU, since 23/12/2026) with the same result, bit for
// bit: both sides use integer arithmetic and the same comparisons. By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace hyos::mfnr {

struct Offset {
    int dx = 0, dy = 0;
};

struct Image {
    uint8_t* y = nullptr;   // luma, width x height
    uint8_t* uv = nullptr;  // interleaved chroma, width x height/2 bytes
    int width = 0;
    int height = 0;
    int stride = 0;    // luma row pitch in bytes
    int uvStride = 0;  // chroma row pitch in bytes
};

constexpr int kMaxFrames = 16;

struct Stats {
    int frames = 0;
    int reference = 0;                 // index of the frame used as the reference
    double sharpness[kMaxFrames] = {};
    int globalDx[kMaxFrames] = {};     // full-resolution global offset of each frame
    int globalDy[kMaxFrames] = {};
    double meanWeight[kMaxFrames] = {};  // 0..1: share of each frame in the result
    double noise[8] = {};              // luma noise (2x2 block mean) per brightness bin
    double milliseconds = 0;
    bool acceleratedAlign = false;     // every full-resolution tile alignment ran on the accelerator
    bool acceleratedMerge = false;     // the merge ran on the accelerator
    int leftOut = 0;                   // frames left out for their exposure (step 0 of mfnr.cpp)
    double level[kMaxFrames] = {};     // mean luma of each frame
    bool warped = false;               // the frames were warped by the Warper (step 3b of mfnr.cpp)
    double warpMilliseconds = 0;       // the sub-pixel refinement, the fields and the warps
    double subpixel = 0;               // mean |fraction| of the tile offsets (pixels), with a Warper
};

// The two heavy steps on other hardware. Each gives the CPU result exactly or returns false, and
// then the CPU does that step.
class Accelerator {
public:
    virtual ~Accelerator() = default;
    virtual const char* name() const = 0;
    // Full-resolution alignment of `frame` to `ref`, tile by tile (tiles of `tile` pixels, row-major):
    // for each tile the offset within +-radius of predicted[t] with the least cost, the CPU rules:
    // the compared rectangle shrunk so every candidate stays inside the frame (no search when it is
    // under 4x4), SAD on every second pixel, cost 100 * SAD + samples * |offset - predicted|, the
    // first minimum in dy-major order.
    virtual bool alignTiles(const Image& ref, const Image& frame, int tile, int radius,
                            const std::vector<Offset>& predicted, std::vector<Offset>& aligned) = 0;
    // The merge (step 5 of mfnr.cpp) into out: offsets[i] are the tile offsets of frame i (the
    // reference's are ignored), t0q/t1q the thresholds per brightness bin (quarter levels);
    // weights[i] gets the sum of the Q8 weights given to frame i.
    virtual bool mergeBlocks(const std::vector<Image>& frames, int ref, int tile,
                             const std::vector<std::vector<Offset>>& offsets, const int* t0q, const int* t1q,
                             const Image& out, std::vector<uint64_t>& weights) = 0;
};

// Displacement field of a frame for a Warper: 33x33 points over the frame, point (i, j) at
// (j W / 32, i H / 32), in pixels and in the sense of Offset (the frame pixel at p + d matches the
// reference pixel p), interpolated between the points.
constexpr int kFieldSize = 33;
struct Field {
    float dx[kFieldSize][kFieldSize] = {};
    float dy[kFieldSize][kFieldSize] = {};
};

// A geometric warp on other hardware (plugins/hwproc/plugin.cpp: the Exynos GDC): warped[i](p) =
// frames[i](p + field(p)) for every i in `which`, into images of the frames' size that the warper keeps
// until it is destroyed; the other entries of warped are copies of frames. False when it cannot (the
// merge then goes on with the frames as they are, aligned to the whole pixel).
class Warper {
public:
    virtual ~Warper() = default;
    virtual const char* name() const = 0;
    virtual bool warp(const std::vector<Image>& frames, const std::vector<int>& which,
                      const std::vector<Field>& fields, std::vector<Image>& warped) = 0;
};

// OpenCL on the GPU (the vendor libOpenCL.so, opened at run time): nullptr when there is no usable
// OpenCL device; *error then says why.
std::unique_ptr<Accelerator> createOpenCl(const char** error);

// Index of the sharpest frame (Laplacian energy of the 1/4 luma).
int sharpest(const std::vector<Image>& frames, double* scores);

// Merges the frames into out, which has the size of the frames. The frames are not changed. With
// three frames or more, those at another exposure (mean luma off the median frame's by more than
// 1.2x) are left out first.
// Returns false when the sizes do not match or a frame is too small to align (out untouched).
// With an accelerator the two heavy steps try it first. With a warper the frames are aligned to a
// fraction of a pixel by a smooth warp before the merge (step 3b of mfnr.cpp).
bool merge(const std::vector<Image>& frames, const Image& out, Stats* stats, int threads,
           Accelerator* accelerator = nullptr, Warper* warper = nullptr);

}  // namespace hyos::mfnr
