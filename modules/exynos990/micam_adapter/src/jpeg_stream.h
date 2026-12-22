// HyOS990: JPEG stream helpers of the hardware JPEG path (service/jpeg_compat.cpp, src/hwjpeg.cpp):
// the zig-zag order of the quantization tables, the libjpeg quality scaling of the standard tables
// (for the device test) and the part of a finished baseline stream that follows its SOI and
// application segments, so it can be appended after the markers another encoder already wrote.
// Header only, no libjpeg. By At30c, GPL-3.0-or-later.
#pragma once

#include <cstddef>
#include <cstdint>

namespace hyos::jpegstream {

// The natural (row-major) index of the k-th coefficient in zig-zag order (ITU-T T.81, figure A.6).
inline constexpr uint8_t kNaturalOrder[64] = {
     0,  1,  8, 16,  9,  2,  3, 10, 17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};

// The example quantization tables of ITU-T T.81 annex K (K.1 luminance, K.2 chrominance), in
// natural order: the base tables libjpeg scales by the quality.
inline constexpr uint8_t kStdLuma[64] = {
    16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19,  26,  58,  60,  55,
    14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29,  51,  87,  80,  62,
    18, 22, 37, 56, 68, 109, 103,  77,  24, 35, 55, 64,  81, 104, 113,  92,
    49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103,  99};
inline constexpr uint8_t kStdChroma[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,  18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,  47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,  99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,  99, 99, 99, 99, 99, 99, 99, 99};

// A quantization table in natural order to zig-zag order (the order of a DQT segment and of the
// SMFC table registers). False if a value is outside 1..255 (baseline).
template <typename T>
bool toZigzag(const T natural[64], uint8_t zigzag[64]) {
    for (int k = 0; k < 64; ++k) {
        const unsigned v = natural[kNaturalOrder[k]];
        if (v < 1 || v > 255) return false;
        zigzag[k] = static_cast<uint8_t>(v);
    }
    return true;
}

// libjpeg's jpeg_set_quality with force_baseline: a quality of 1..100 scales a base table
// (jpeg_quality_scaling, then jpeg_add_quant_table clamped to 1..255). Natural order in and out.
inline void scaleTable(const uint8_t base[64], int quality, uint8_t out[64]) {
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    const long scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    for (int i = 0; i < 64; ++i) {
        long v = (base[i] * scale + 50) / 100;
        if (v < 1) v = 1;
        if (v > 255) v = 255;
        out[i] = static_cast<uint8_t>(v);
    }
}

struct Body {
    size_t begin = 0, end = 0;  // [begin, end): the first table or frame segment to the EOI included
    uint32_t width = 0, height = 0;
    int components = 0;
};

// Validates a baseline JPEG stream (SOI, segments, one SOF0 or SOF1 frame, SOS, entropy-coded data,
// EOI) and finds the part after the SOI and any APPn or COM segments before the first other
// segment. The EOI is searched backwards from the end, since the hardware may leave padding after it.
inline bool findBody(const uint8_t* s, size_t n, Body* out) {
    if (s == nullptr || out == nullptr || n < 4 || s[0] != 0xFF || s[1] != 0xD8) return false;
    Body body;
    bool begun = false, frame = false;
    size_t pos = 2;
    while (pos + 4 <= n) {
        if (s[pos] != 0xFF) return false;
        while (pos + 4 <= n && s[pos + 1] == 0xFF) ++pos;  // fill bytes
        if (pos + 4 > n) return false;
        const uint8_t marker = s[pos + 1];
        // Standalone markers have no place before the scan.
        if (marker == 0x00 || marker == 0x01 || marker == 0xD8 || marker == 0xD9 || (marker >= 0xD0 && marker <= 0xD7))
            return false;
        const size_t length = (static_cast<size_t>(s[pos + 2]) << 8) | s[pos + 3];
        if (length < 2 || pos + 2 + length > n) return false;
        const bool application = (marker >= 0xE0 && marker <= 0xEF) || marker == 0xFE;
        if (!application && !begun) {
            body.begin = pos;
            begun = true;
        }
        if (marker == 0xC0 || marker == 0xC1) {  // baseline or extended sequential Huffman frame
            if (frame || length < 8 || s[pos + 4] != 8) return false;
            body.height = (static_cast<uint32_t>(s[pos + 5]) << 8) | s[pos + 6];
            body.width = (static_cast<uint32_t>(s[pos + 7]) << 8) | s[pos + 8];
            body.components = s[pos + 9];
            if (length != 8 + 3 * static_cast<size_t>(body.components)) return false;
            frame = true;
        } else if (marker >= 0xC2 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
            return false;  // progressive, lossless, hierarchical or arithmetic frames
        } else if (marker == 0xDA) {  // start of scan: the entropy-coded data follows
            if (!frame || !begun) return false;
            const size_t data = pos + 2 + length;
            for (size_t i = n - 2; i + 1 > data; --i) {
                if (s[i] == 0xFF && s[i + 1] == 0xD9) {
                    body.end = i + 2;
                    *out = body;
                    return true;
                }
                if (i == data) break;
            }
            return false;
        }
        pos += 2 + length;
    }
    return false;
}

}  // namespace hyos::jpegstream
