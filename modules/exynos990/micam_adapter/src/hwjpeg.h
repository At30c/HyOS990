// HyOS990: our own client of the Exynos 990 hardware JPEG encoder (SMFC, "Still MFC", the kernel's
// exynos-jpeg V4L2 m2m driver, /dev/video12), without Samsung's libhwjpeg. It compresses a 4:2:0
// image in our memory into a baseline JPEG stream. Driver rules this follows
// (drivers/media/platform/exynos/smfc of the LineageOS kernel):
// - the formats choose the direction: a YUV format on the OUTPUT queue and JPEG on CAPTURE compress
//   (smfc_v4l2_prepare_s_fmt);
// - YUV420 three-plane (V4L2_PIX_FMT_YUV420) in one buffer has no stride: the Cb plane starts right
//   after width x height luma bytes and Cr a quarter of that later (smfc_hwconfigure_image_base);
// - custom quantization tables (V4L2_CID_JPEG_QTABLES2, 2 x 64 bytes, luma then chroma) go to the
//   table registers as given, in zig-zag order (the driver's own default tables are zig-zag), and
//   replace the quality factor; the Huffman tables are the standard ones of ITU-T T.81 annex K;
// - the hardware writes the whole stream (SOI, tables, frame, scan, entropy data, EOI); the capture
//   payload is its length;
// - the driver programs no stream size limit for compression, so the output buffer must hold the
//   largest stream: outputBytes() gives 4 bytes per pixel, against 1.5 for the raw 4:2:0 image;
// - sizes: even, 16 to 16368 pixels.
// Buffers go to the driver as user pointers (vb2 dma-sg pins them and keeps the caches in step).
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hyos::smfc {

struct Request {
    const uint8_t* yuv = nullptr;  // I420: luma, then Cb and Cr (width/2 x height/2), page aligned
    size_t yuvBytes = 0;           // bytes mapped at yuv, at least width * height * 3 / 2
    uint32_t width = 0, height = 0;
    uint8_t qtables[2][64] = {};   // luma, chroma; zig-zag order, 1..255
    uint8_t* out = nullptr;        // page aligned
    size_t outBytes = 0;           // at least outputBytes(width, height)
};

// Bytes the output buffer of a width x height image must have (page multiple).
size_t outputBytes(uint32_t width, uint32_t height);

// True when the hardware takes this size.
bool sizeSupported(uint32_t width, uint32_t height);

// Compresses; returns the length of the stream written at out, or 0 on any failure (logged).
size_t encode(const Request& request, int timeoutMs = 2000);

}  // namespace hyos::smfc
