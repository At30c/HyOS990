// HyOS990: our own client of the Exynos 990 memory-to-memory scaler (MSCL, the kernel's
// exynos5-scaler V4L2 m2m driver, /dev/video50). It crops, scales and converts semi-planar YUV
// 4:2:0 between DMA-BUFs in hardware, without the Samsung libexynosscaler/libacryl libraries and
// without a CPU copy. Driver rules this follows (drivers/media/platform/exynos/scaler/scaler-core.c
// of the LineageOS kernel):
// - the format width is the luma row stride and the format height the luma rows: the driver
//   ignores bytesperline and data_offset and puts a single-buffer chroma right after
//   width x height (sc_get_bufaddr), so a gralloc buffer with stride S is described as S wide and
//   the picture is chosen with S_CROP (which also gives the zoom crop);
// - the scaling ratio is computed when the buffers are requested (sc_vb2_queue_setup), so any
//   change of format or crop restarts the queues (STREAMOFF, REQBUFS 0, S_FMT, S_CROP, REQBUFS 1,
//   STREAMON; no memory is allocated with DMA-BUF buffers);
// - limits of the 990 variant: 16..8192 pixels in, 4..8192 out, up to 8x up and 16x down (4x in
//   one pass, more with the pre-scaler);
// - at 1:1 the polyphase filters take phase 0 of their "8:8" tables, the identity (512 on the
//   centre tap, 0 on the others: sc_coef_8t_org and sc_coef_4t_org in scaler-regs.c), so a
//   same-size pass copies every sample exactly, and a pass from a buffer into itself is safe: each
//   output pixel only depends on the input pixel at the same place, read before it is written
//   (the neighbours the filter still reads weigh 0). The NV21 to NV12 swap of the photo frames
//   runs that way, in place (src/gralloc.cpp);
// - the mirror is the driver's V4L2_CID_HFLIP and V4L2_CID_VFLIP (SCALER_FLIP_Y_EN and
//   SCALER_FLIP_X_EN in SCALER_ROT_CFG), applied on every job from the context's state; a mirror
//   reads the opposite side of the picture, so it never runs in place.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::mscl {

struct Rect {
    uint32_t x = 0, y = 0, w = 0, h = 0;
};

enum class Format {
    kNv12,   // one buffer, chroma U-V after the luma
    kNv21,   // one buffer, chroma V-U after the luma
    kNv12M,  // luma and chroma (U-V) in two buffers (the Exynos recording format, 0x105)
    kNv21M,  // luma and chroma (V-U) in two buffers
};

struct Frame {
    Format format = Format::kNv21;
    uint32_t stride = 0;  // luma row stride in pixels (the format width)
    uint32_t rows = 0;    // luma rows (the format height); the single-buffer chroma follows them
    int fd[2] = {-1, -1};  // DMA-BUFs: fd[1] is the chroma buffer of the two-buffer formats
    Rect rect;             // the picture: the source region to read, the destination region to fill
};

enum class Flip {
    kNone,
    kHorizontal,  // columns reversed (left-right mirror)
    kVertical,    // rows reversed (top-bottom mirror)
};

// Scales src.rect of src into dst.rect of dst (chroma order converted as needed), blocking until
// the hardware is done (at most timeoutMs). False when the device, a format, a size or the ratio
// is refused, or on a timeout: the caller then falls back to the CPU.
// Every job tells the driver a frame rate (SC_CID_FRAMERATE): the driver then holds the bus (INT)
// and memory (MIF) frequencies for it for 50 ms. The rate asks for a ~5 ms job (23/12/2026).
bool scale(const Frame& src, const Frame& dst, int timeoutMs = 200);

// The same with the picture mirrored. src and dst are different buffers (false otherwise, as far
// as their descriptors tell: the caller makes sure they are not the same DMA-BUF).
bool mirror(const Frame& src, const Frame& dst, Flip flip, int timeoutMs = 200);

// True while /data/vendor/camera/hyos_mscl_software exists: the photo steps moved to the MSCL
// (the chroma swap and the mirror) run on the CPU again, for comparisons. Checked at most once a
// second.
bool softwareForced();

// True when the ratio from `in` to `out` pixels is within the hardware limits (8x up, 16x down).
bool ratioSupported(uint32_t in, uint32_t out);

}  // namespace hyos::mscl
