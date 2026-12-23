// HyOS990: the image buffers of rodin's engine as the service's hardware steps see them, and the
// mirror on the MSCL hardware scaler (service/scaler.cpp). By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::micam {

// mialgo2::MiImageBuffer (libcom.xiaomi.pluginutils), the fields used here. format is a HAL pixel
// format (0x23 YCbCr_420_888, 0x11 NV21...). Plugins that build it by hand may leave fd[] at 0
// (rodin's swflip): the buffer is then found from plane[0] (src/dmabuf_find.h).
struct ImageBuffer {
    uint32_t format, width, height, stride, scanline, planes;
    uint8_t* plane[3];
    int fd[3];  // +48: the DMA-BUF of each plane
};
static_assert(__builtin_offsetof(ImageBuffer, plane) == 24 && __builtin_offsetof(ImageBuffer, fd) == 48,
              "MiImageBuffer layout");

// Mirrors src into dst on the MSCL: the columns reversed (horizontal) or the rows (vertical), the
// chroma order kept. Both semi-planar 4:2:0 (0x23 or 0x11), same size, different DMA-BUFs, with the
// picture filling the buffer in the mirrored direction (stride == width for horizontal, luma rows
// == height for vertical, so no padding moves into the picture). False when any of that does not
// hold or the hardware fails: the caller then mirrors on the CPU.
bool mirrorImage(const ImageBuffer* src, ImageBuffer* dst, bool horizontal);

// Copies src into dst on the MSCL (a 1:1 pass, exact: the identity phase of the filters,
// src/hwscaler.h), with the same conditions as mirrorImage except the padding rule. Used for
// mialgo2::PluginUtils::miCopyBuffer (service/copy_compat.cpp). False: the caller copies on the CPU.
bool copyImage(const ImageBuffer* src, ImageBuffer* dst);

}  // namespace hyos::micam
