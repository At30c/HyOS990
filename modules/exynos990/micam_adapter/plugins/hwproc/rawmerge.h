// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: CPU multi-frame RAW16 burst merge for the MIVI hwproc plugin (plugins/hwproc), our
// replacement of rodin's ArcSoft super night node (RawSuperlightInstance), whose GPU kernels do not
// compute on the Mali-G77 (docs/micam-raw-plugins.md). The sharpest frame of the burst becomes the
// reference; every other frame is aligned to it in whole 2x2 Bayer quads (so the colour filter
// phase never changes), globally and then tile by tile, and averaged in quad by quad with a weight
// that falls with the quad's difference to the reference against the measured noise, so moving
// things and failed alignments fall back to the reference. The result stays RAW16 Bayer with the
// input's black and white levels, ready for the Raw2Yuv development. By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

#include <vector>

namespace hyos::rawmerge {

// One RAW16 frame: one sample per 16-bit word, stride in samples.
struct Raw {
    const uint16_t* data = nullptr;
    int width = 0, height = 0, stride = 0;
};

constexpr int kMaxFrames = 12;

struct Stats {
    int frames = 0;
    int reference = 0;
    double sharpness[kMaxFrames] = {};
    int globalDx[kMaxFrames] = {};  // full-resolution global offset of each frame (even)
    int globalDy[kMaxFrames] = {};
    double meanWeight[kMaxFrames] = {};  // 0..1: share of each frame in the result
    double brightness[kMaxFrames] = {};  // mean level against the burst's median frame
    int dropped = 0;                     // frames left out for another exposure (meanWeight 0)
    double noise[8] = {};                // quad-sum noise (robust sigma) per brightness bin
    double milliseconds = 0;
};

// Merges the frames into out (same width and height, written with out.stride). black: the mean
// black level; white: the white level (only the guide used for alignment and the brightness bins
// depend on them). Frames whose mean level is off the burst's median frame by more than
// kExposureTolerance (a frame taken before or after a manual exposure took effect) are left out.
// Returns false when the sizes do not match or the frames are too small (out untouched).
constexpr double kExposureTolerance = 1.35;
bool merge(const std::vector<Raw>& frames, uint16_t* out, int outStride, float black, float white, Stats* stats,
           int threads);

}  // namespace hyos::rawmerge
