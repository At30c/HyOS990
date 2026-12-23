// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// HyOS990: the few gralloc 4 metadata values the Stable-C mapper over gralloc 4 reads or writes
// itself (mapper4.cpp). Everything else passes through as bytes: the gralloc 4 encoding
// (frameworks/native/libs/gralloc/types Gralloc4.cpp, encodeMetadata: the MetadataType header,
// a string as int64 length plus bytes and an int64 value, then the value) is the encoding the
// Stable-C clients decode (IMapperMetadataTypes.h).

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <string>
#include <string_view>
#include <vector>

namespace hyos::gralloc4 {

inline constexpr char kStandardName[] = "android.hardware.graphics.common.StandardMetadataType";

// android.hardware.graphics.common.StandardMetadataType.
enum StandardType : int64_t {
    kBufferId = 1,
    kName = 2,
    kWidth = 3,
    kHeight = 4,
    kLayerCount = 5,
    kPixelFormatRequested = 6,
    kPixelFormatFourcc = 7,
    kPixelFormatModifier = 8,
    kUsage = 9,
    kAllocationSize = 10,
    kProtectedContent = 11,
    kCompression = 12,
    kInterlaced = 13,
    kChromaSiting = 14,
    kPlaneLayouts = 15,
    kCrop = 16,
    kDataspace = 17,
    kBlendMode = 18,
    kSmpte2086 = 19,
    kCta861_3 = 20,
    kSmpte2094_40 = 21,
    kSmpte2094_10 = 22,
    kStride = 23,
};

class MetadataReader {
  public:
    MetadataReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    bool integer(int64_t* value) { return raw(value, sizeof(*value)); }

    bool string(std::string* value) {
        int64_t length = 0;
        if (!integer(&length) || length < 0 || static_cast<uint64_t>(length) > size_ - offset_) return fail();
        value->assign(reinterpret_cast<const char*>(data_ + offset_), static_cast<size_t>(length));
        offset_ += static_cast<size_t>(length);
        return true;
    }

    // The MetadataType header of a standard value.
    bool standardHeader(int64_t type) {
        std::string name;
        int64_t value = 0;
        return string(&name) && integer(&value) && name == kStandardName && value == type ? true : fail();
    }

    bool done() const { return ok_ && offset_ == size_; }

  private:
    bool raw(void* out, size_t length) {
        if (!ok_ || length > size_ - offset_) return fail();
        memcpy(out, data_ + offset_, length);
        offset_ += length;
        return true;
    }
    bool fail() {
        ok_ = false;
        return false;
    }

    const uint8_t* data_;
    size_t size_;
    size_t offset_ = 0;
    bool ok_ = true;
};

class MetadataWriter {
  public:
    void integer(int64_t value) { raw(&value, sizeof(value)); }
    void string(std::string_view value) {
        integer(static_cast<int64_t>(value.size()));
        raw(value.data(), value.size());
    }
    void standardHeader(int64_t type) {
        string(kStandardName);
        integer(type);
    }
    std::vector<uint8_t>& bytes() { return bytes_; }

  private:
    void raw(const void* data, size_t length) {
        const uint8_t* p = static_cast<const uint8_t*>(data);
        bytes_.insert(bytes_.end(), p, p + length);
    }
    std::vector<uint8_t> bytes_;
};

// A standard value of one 64-bit integer (WIDTH, HEIGHT, ALLOCATION_SIZE, USAGE, STRIDE...).
inline std::vector<uint8_t> encodeStandardInteger(int64_t type, uint64_t value) {
    MetadataWriter writer;
    writer.standardHeader(type);
    writer.integer(static_cast<int64_t>(value));
    return std::move(writer.bytes());
}

inline bool decodeStandardInteger(const std::vector<uint8_t>& bytes, int64_t type, uint64_t* value) {
    MetadataReader reader(bytes.data(), bytes.size());
    int64_t v = 0;
    if (!reader.standardHeader(type) || !reader.integer(&v) || !reader.done()) return false;
    *value = static_cast<uint64_t>(v);
    return true;
}

// android.hardware.graphics.common.PlaneLayout, without the components.
struct PlaneLayout {
    int64_t offsetInBytes = 0;
    int64_t sampleIncrementInBits = 0;
    int64_t strideInBytes = 0;
    int64_t widthInSamples = 0;
    int64_t heightInSamples = 0;
    int64_t totalSizeInBytes = 0;
    int64_t horizontalSubsampling = 0;
    int64_t verticalSubsampling = 0;
};

inline bool decodePlaneLayouts(const std::vector<uint8_t>& bytes, std::vector<PlaneLayout>* planes) {
    MetadataReader reader(bytes.data(), bytes.size());
    int64_t count = 0;
    if (!reader.standardHeader(kPlaneLayouts) || !reader.integer(&count) || count < 0 || count > 16) return false;
    planes->clear();
    for (int64_t i = 0; i < count; ++i) {
        int64_t components = 0;
        if (!reader.integer(&components) || components < 0 || components > 16) return false;
        for (int64_t c = 0; c < components; ++c) {
            std::string name;
            int64_t value = 0, offsetInBits = 0, sizeInBits = 0;
            if (!reader.string(&name) || !reader.integer(&value) || !reader.integer(&offsetInBits) ||
                !reader.integer(&sizeInBits))
                return false;
        }
        PlaneLayout p;
        if (!reader.integer(&p.offsetInBytes) || !reader.integer(&p.sampleIncrementInBits) ||
            !reader.integer(&p.strideInBytes) || !reader.integer(&p.widthInSamples) ||
            !reader.integer(&p.heightInSamples) || !reader.integer(&p.totalSizeInBytes) ||
            !reader.integer(&p.horizontalSubsampling) || !reader.integer(&p.verticalSubsampling))
            return false;
        planes->push_back(p);
    }
    return reader.done();
}

// STRIDE is a uint32_t (StandardMetadataType.aidl) and must equal AllocationResult::stride: the
// HyperOS libui (Gralloc5Mapper::validateBufferSize) refuses an imported buffer whose STRIDE differs
// from the stride it was allocated with. Gralloc 4 has no STRIDE, so the Stable-C mapper and the
// AIDL allocator over it both take it from this one function, on the same PLANE_LAYOUTS: the pixel
// stride of the first plane (row pitch over bytes per sample, which is Arm's alloc_width for linear
// formats); the row pitch itself when the plane has no whole sample size (Arm's rule for RAW10 and
// RAW12: pixel stride = byte stride); the width when there is no usable layout (AFBC).
inline std::vector<uint8_t> encodeStandardU32(int64_t type, uint32_t value) {
    MetadataWriter writer;
    writer.standardHeader(type);
    std::vector<uint8_t>& bytes = writer.bytes();
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&value);
    bytes.insert(bytes.end(), p, p + sizeof(value));
    return std::move(bytes);
}

inline bool decodeStandardU32(const std::vector<uint8_t>& bytes, int64_t type, uint32_t* value) {
    if (bytes.size() < sizeof(*value)) return false;
    const size_t header = bytes.size() - sizeof(*value);
    MetadataReader reader(bytes.data(), header);
    if (!reader.standardHeader(type) || !reader.done()) return false;
    memcpy(value, bytes.data() + header, sizeof(*value));
    return true;
}

inline uint32_t strideFor(const std::vector<uint8_t>& planeLayouts, uint32_t width) {
    std::vector<PlaneLayout> planes;
    if (!decodePlaneLayouts(planeLayouts, &planes) || planes.empty()) return width;
    const PlaneLayout& p = planes.front();
    if (p.strideInBytes <= 0 || p.strideInBytes > INT32_MAX) return width;
    if (p.sampleIncrementInBits > 0 && (p.strideInBytes * 8) % p.sampleIncrementInBits == 0)
        return static_cast<uint32_t>(p.strideInBytes * 8 / p.sampleIncrementInBits);
    return static_cast<uint32_t>(p.strideInBytes);
}

}  // namespace hyos::gralloc4
