// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame noise reduction for the MIVI hwproc plugin (plugins/hwproc). The
// sharpest frame of a burst becomes the reference (BSS); every other frame is aligned to it tile
// by tile and averaged in, with each 2x2 block weighted by how far it is from the reference
// against the measured noise, so moving things and failed alignments fall back to the reference.
// Works on 8-bit YUV 4:2:0 with interleaved chroma (NV21 or NV12: the chroma order does not
// matter). By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>
#include <vector>

namespace hyos::mfnr {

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
};

// Index of the sharpest frame (Laplacian energy of the 1/4 luma).
int sharpest(const std::vector<Image>& frames, double* scores);

// Merges the frames into out, which has the size of the frames. The frames are not changed.
// Returns false when the sizes do not match or a frame is too small to align (out untouched).
bool merge(const std::vector<Image>& frames, const Image& out, Stats* stats, int threads);

}  // namespace hyos::mfnr
