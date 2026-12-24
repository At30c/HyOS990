// HyOS990: our own client of the Exynos 990 GDC, the camera's memory-to-memory geometric warp
// (the kernel's camerapp-gdc v3.1.0 V4L2 m2m driver, node "camerapp-gdc:m2m", /dev/video155 on the
// S20+). It resamples a semi-planar YUV 4:2:0 frame through a 33x33 grid of displacements in
// hardware: luma bicubic, chroma bilinear, edges clamped to the nearest pixels. It is the Exynos
// counterpart of the warp engine the nezha camera uses for its multi-frame alignment (Qualcomm EVA,
// docs/micam-adapter.md). Driver rules this follows (drivers/media/platform/exynos/camera-pp/gdc of
// the LineageOS kernel):
// - one-buffer NV12/NV21 put the chroma right after width x height (gdc_get_bufaddr): the format
//   width is the row stride;
// - 96x64 to 8192x6144 in and out, output width a multiple of 4 and height of 2;
// - the warp is struct gdc_crop_param, given with VIDIOC_S_EXT_CTRLS
//   (V4L2_CID_CAMERAPP_GDC_GRID_CONTROL) and read on every job: the input crop and, with
//   use_calculated_grid, the grid written to the GDC_GRID_DX/DY registers as they are. Measured on the
//   device (tests/gdc_test.cpp, 23/12/2026): grid point (i, j) sits at (j / 32, i / 32) of the input
//   crop, and the grid is a virtual 8192 x 6144 over the crop with 512 units per virtual step, whatever
//   the crop's aspect: a displacement of dx units is dx x width / 2^22 pixels across and dy x height /
//   (3 x 2^20) pixels down (unitsX and unitsY below), and a positive value makes the output read the
//   input further right or down. The zero grid gives the input back exactly; a full 4032x3024 job took
//   76 ms with the camera closed (no INTCAM QoS: the driver only holds one when the device tree asks);
// - the device sits in the camera's MCSC power and clock domain (UMUX_CLKCMU_MCSC_GDC, sysmmu_mcsc0
//   in exynos9830-camera.dtsi); the driver powers it per job.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::gdc {

enum class Format {
    kNv12,  // one buffer, chroma U-V after the luma
    kNv21,  // one buffer, chroma V-U after the luma
};

struct Frame {
    Format format = Format::kNv12;
    uint32_t width = 0;   // luma row stride in pixels, also the picture width
    uint32_t height = 0;  // luma rows
    int fd = -1;          // DMA-BUF
};

constexpr int kGridX = 33, kGridY = 33;

// Displacements of the 33x33 grid points, in hardware units: the output pixel at a grid point reads the
// input at the point moved by them, and the hardware interpolates between the points.
struct Grid {
    int32_t dx[kGridY][kGridX] = {};
    int32_t dy[kGridY][kGridX] = {};
};

// Grid units of a displacement of px (py) input pixels for a crop `width` wide (`height` high).
inline int32_t unitsX(double px, uint32_t width) {
    const double u = px * 4194304.0 / width;
    return static_cast<int32_t>(u < 0 ? u - 0.5 : u + 0.5);
}
inline int32_t unitsY(double py, uint32_t height) {
    const double u = py * 3145728.0 / height;
    return static_cast<int32_t>(u < 0 ? u - 0.5 : u + 0.5);
}

// Warps src into dst (the same size, or a scale up to 2x) through the grid, blocking until the
// hardware is done (at most timeoutMs). False when the device, a format or a size is refused, or on
// a timeout: the caller then falls back to the CPU.
bool warp(const Frame& src, const Frame& dst, const Grid& grid, int timeoutMs = 500);

}  // namespace hyos::gdc
