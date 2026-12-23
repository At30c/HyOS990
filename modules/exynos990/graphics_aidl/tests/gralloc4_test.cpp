// Copyright (c) 2026 At30c
// SPDX-License-Identifier: GPL-3.0-or-later
//
// HyOS990: host test of the Stable-C mapper over gralloc 4 (src/gralloc4/mapper4.cpp) and of the
// allocator request translation (src/gralloc4/allocator4_logic.h), run by scripts/graphics_build.sh.
// A fake backend behaves like Arm's HIDL mapper 4.0 where it matters: it refuses handles it did not
// import, encodes the metadata like gralloc 4 (MetadataType header, then the value), does not know
// STRIDE, and reports ALLOCATION_SIZE as the whole allocation. Buffers are memfds of the real
// sizes, so lseek gives the DMA-BUF size as on the device. Formats: YCbCr_420_888, Exynos NV12M
// (0x105, luma and chroma in two fds), RAW16, BLOB, RGBA_8888 and RAW10.
// By At30c, GPL-3.0-or-later.

#include <android/hardware/graphics/mapper/IMapper.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "gralloc4/allocator4_logic.h"
#include "gralloc4/backend4.h"
#include "gralloc4/metadata4.h"

namespace hyos::gralloc4 {
void setMapperBackendForTest(Backend* b);
Backend* hidl4Backend(bool, const char** error) {
    if (error) *error = "host";
    return nullptr;
}
}  // namespace hyos::gralloc4

extern "C" int __android_log_print(int, const char*, const char*, ...) { return 0; }
extern "C" uint32_t ANDROID_HAL_STABLEC_VERSION;

// libcutils stand-ins.
extern "C" native_handle_t* native_handle_create(int numFds, int numInts) {
    auto* h = static_cast<native_handle_t*>(calloc(1, sizeof(native_handle_t) + sizeof(int) * (numFds + numInts)));
    h->version = sizeof(native_handle_t);
    h->numFds = numFds;
    h->numInts = numInts;
    return h;
}
extern "C" int native_handle_close(const native_handle_t* h) {
    for (int i = 0; i < h->numFds; ++i) close(h->data[i]);
    return 0;
}
extern "C" int native_handle_delete(native_handle_t* h) {
    free(h);
    return 0;
}

using namespace hyos::gralloc4;

namespace {

int failures = 0;
#define CHECK(cond, ...)                         \
    do {                                         \
        const bool passed_ = (cond);             \
        printf("%s: ", passed_ ? "ok" : "FAIL"); \
        printf(__VA_ARGS__);                     \
        printf("\n");                            \
        if (!passed_) ++failures;                \
    } while (0)

bool isOpen(int fd) { return fd >= 0 && fcntl(fd, F_GETFD) != -1; }

int memfd(const char* name, size_t size) {
    int fd = memfd_create(name, MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, static_cast<off_t>(size)) != 0) abort();
    return fd;
}

struct Component {
    int64_t type;  // PlaneLayoutComponentType
    int64_t offsetInBits;
    int64_t sizeInBits;
};
struct Plane {
    std::vector<Component> components;
    PlaneLayout layout;
};

std::vector<uint8_t> encodePlanes(const std::vector<Plane>& planes) {
    MetadataWriter w;
    w.standardHeader(kPlaneLayouts);
    w.integer(static_cast<int64_t>(planes.size()));
    for (const Plane& p : planes) {
        w.integer(static_cast<int64_t>(p.components.size()));
        for (const Component& c : p.components) {
            w.string("android.hardware.graphics.common.PlaneLayoutComponentType");
            w.integer(c.type);
            w.integer(c.offsetInBits);
            w.integer(c.sizeInBits);
        }
        const PlaneLayout& l = p.layout;
        for (int64_t v : {l.offsetInBytes, l.sampleIncrementInBits, l.strideInBytes, l.widthInSamples,
                          l.heightInSamples, l.totalSizeInBytes, l.horizontalSubsampling, l.verticalSubsampling})
            w.integer(v);
    }
    return w.bytes();
}

// gralloc 4 PIXEL_FORMAT_REQUESTED: the header, then an int32.
std::vector<uint8_t> encodeFormat(int32_t format) {
    MetadataWriter w;
    w.standardHeader(kPixelFormatRequested);
    std::vector<uint8_t> bytes = w.bytes();
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&format);
    bytes.insert(bytes.end(), p, p + sizeof(format));
    return bytes;
}

struct Buffer {
    int id;
    int32_t format;
    uint32_t width, height;
    std::vector<Plane> planes;
    uint64_t allocationSize;  // what Arm reports: the whole allocation
    std::vector<size_t> fdSizes;
    std::map<std::pair<std::string, int64_t>, std::vector<uint8_t>> settable;
};

constexpr int64_t kY = 1, kCb = 2, kCr = 4, kRaw = 1 << 20;

class Fake final : public Backend {
  public:
    std::map<int, Buffer> buffers;
    std::map<const native_handle_t*, int> imported;
    int imports = 0, frees = 0;
    // Last lock.
    int32_t lockLeft = -1, lockTop = -1, lockWidth = -1, lockHeight = -1;
    bool lockFenceOpen = false;
    int lastReleaseFence = -1, lastFlushFence = -1;
    DescriptorInfo lastInfo;
    uint8_t reserved[64] = {};
    uint8_t pixels[16] = {};

    native_handle_t* raw(int id) {
        const Buffer& b = buffers.at(id);
        native_handle_t* h = native_handle_create(static_cast<int>(b.fdSizes.size()), 1);
        for (size_t i = 0; i < b.fdSizes.size(); ++i) h->data[i] = memfd("buffer", b.fdSizes[i]);
        h->data[h->numFds] = id;
        return h;
    }

    const Buffer* find(buffer_handle_t h) {
        auto it = imported.find(h);
        return it == imported.end() ? nullptr : &buffers.at(it->second);
    }

    int32_t importBuffer(const native_handle_t* raw, buffer_handle_t* out) override {
        if (raw->numInts < 1 || !buffers.count(raw->data[raw->numFds])) return kBadBuffer;
        native_handle_t* h = native_handle_create(raw->numFds, raw->numInts);
        for (int i = 0; i < raw->numFds; ++i) h->data[i] = dup(raw->data[i]);
        for (int i = 0; i < raw->numInts; ++i) h->data[raw->numFds + i] = raw->data[raw->numFds + i];
        imported[h] = raw->data[raw->numFds];
        ++imports;
        *out = h;
        return kNone;
    }
    int32_t freeBuffer(buffer_handle_t b) override {
        if (!imported.count(b)) return kBadBuffer;
        imported.erase(b);
        native_handle_close(b);
        native_handle_delete(const_cast<native_handle_t*>(b));
        ++frees;
        return kNone;
    }
    int32_t transportSize(buffer_handle_t b, uint32_t* fds, uint32_t* ints) override {
        if (!find(b)) return kBadBuffer;
        *fds = static_cast<uint32_t>(b->numFds);
        *ints = static_cast<uint32_t>(b->numInts);
        return kNone;
    }
    int32_t lock(buffer_handle_t b, uint64_t usage, int32_t left, int32_t top, int32_t width, int32_t height,
                 int fence, void** data) override {
        if (!find(b)) return kBadBuffer;
        if (!(usage & 0xff)) return kBadValue;
        lockLeft = left, lockTop = top, lockWidth = width, lockHeight = height;
        lockFenceOpen = fence < 0 || isOpen(fence);
        *data = pixels;
        return kNone;
    }
    int32_t unlock(buffer_handle_t b, int* releaseFence) override {
        if (!find(b)) return kBadBuffer;
        *releaseFence = lastReleaseFence = open("/dev/null", O_RDONLY | O_CLOEXEC);
        return kNone;
    }
    int32_t flush(buffer_handle_t b, int* releaseFence) override {
        if (!find(b)) return kBadBuffer;
        int p[2];
        if (pipe(p) != 0) abort();
        if (write(p[1], "x", 1) != 1) abort();  // already signaled
        close(p[1]);
        *releaseFence = lastFlushFence = p[0];
        return kNone;
    }
    int32_t reread(buffer_handle_t b) override { return find(b) ? kNone : kBadBuffer; }
    int32_t get(buffer_handle_t h, const MetadataType& type, std::vector<uint8_t>* value) override {
        const Buffer* b = find(h);
        if (!b) return kBadBuffer;
        auto custom = b->settable.find({type.name, type.value});
        if (custom != b->settable.end()) {
            *value = custom->second;
            return kNone;
        }
        if (type.name != kStandardName) return kUnsupported;
        switch (type.value) {
            case kWidth: *value = encodeStandardInteger(kWidth, b->width); return kNone;
            case kHeight: *value = encodeStandardInteger(kHeight, b->height); return kNone;
            case kAllocationSize: *value = encodeStandardInteger(kAllocationSize, b->allocationSize); return kNone;
            case kPixelFormatRequested: *value = encodeFormat(b->format); return kNone;
            case kPlaneLayouts: *value = encodePlanes(b->planes); return kNone;
            default: return kUnsupported;  // STRIDE included, as in gralloc 4
        }
    }
    int32_t set(buffer_handle_t h, const MetadataType& type, const uint8_t* value, size_t size) override {
        const Buffer* b = find(h);
        if (!b) return kBadBuffer;
        if (type.name == kStandardName && type.value != kDataspace) return kUnsupported;
        buffers.at(b->id).settable[{type.name, type.value}] = std::vector<uint8_t>(value, value + size);
        return kNone;
    }
    int32_t listSupported(std::vector<MetadataDescription>* types) override {
        types->clear();
        for (int64_t t : {kBufferId, kName, kWidth, kHeight, kPixelFormatRequested, kAllocationSize, kPlaneLayouts,
                          kDataspace})
            types->push_back({{kStandardName, t}, "", true, t == kDataspace});
        types->push_back({{"arm.graphics.ArmMetadataType", 1}, "plane fds", true, false});
        return kNone;
    }
    int32_t dumpBuffer(buffer_handle_t h, std::vector<MetadataEntry>* entries) override {
        const Buffer* b = find(h);
        if (!b) return kBadBuffer;
        entries->clear();
        entries->push_back({{kStandardName, kWidth}, encodeStandardInteger(kWidth, b->width)});
        entries->push_back({{kStandardName, kHeight}, encodeStandardInteger(kHeight, b->height)});
        return kNone;
    }
    int32_t dumpBuffers(std::vector<std::vector<MetadataEntry>>* out) override {
        out->clear();
        for (const auto& [h, id] : imported) {
            out->emplace_back();
            dumpBuffer(h, &out->back());
        }
        return kNone;
    }
    int32_t reservedRegion(buffer_handle_t h, void** region, uint64_t* size) override {
        if (!find(h)) return kBadBuffer;
        *region = reserved;
        *size = sizeof(reserved);
        return kNone;
    }
    int32_t isSupported(const DescriptorInfo& info, bool* supported) override {
        lastInfo = info;
        *supported = true;
        return kNone;
    }
    int32_t allocate(const DescriptorInfo& info, uint32_t, uint32_t*, std::vector<native_handle_t*>*) override {
        lastInfo = info;
        return kUnsupported;
    }
    int32_t allocateDescriptor(const std::vector<uint8_t>&, uint32_t, uint32_t*, std::vector<native_handle_t*>*) override {
        return kUnsupported;
    }
};

// Arm-like layouts of the formats the camera and the codecs use.
void addBuffers(Fake& f) {
    // YCbCr_420_888 1920x1080, luma rows padded to 1984 bytes, one fd.
    Buffer yuv{1, 0x23, 1920, 1080, {}, 0, {}, {}};
    yuv.planes.push_back({{{kY, 0, 8}}, {0, 8, 1984, 1920, 1080, 1984 * 1080, 1, 1}});
    yuv.planes.push_back({{{kCb, 0, 8}, {kCr, 8, 8}}, {1984 * 1080, 16, 1984, 960, 540, 1984 * 540, 2, 2}});
    yuv.allocationSize = 1984 * 1080 * 3 / 2;
    yuv.fdSizes = {static_cast<size_t>(yuv.allocationSize)};
    f.buffers[1] = yuv;
    // Exynos NV12M (0x105): luma and chroma in two DMA-BUFs; Arm reports the sum.
    Buffer nv12m{2, 0x105, 1920, 1080, {}, 0, {}, {}};
    nv12m.planes.push_back({{{kY, 0, 8}}, {0, 8, 1920, 1920, 1080, 1920 * 1088, 1, 1}});
    nv12m.planes.push_back({{{kCb, 0, 8}, {kCr, 8, 8}}, {0, 16, 1920, 960, 540, 1920 * 544, 2, 2}});
    nv12m.allocationSize = 1920 * 1088 + 1920 * 544;
    nv12m.fdSizes = {1920 * 1088, 1920 * 544};
    f.buffers[2] = nv12m;
    // RAW16 4032x3024.
    Buffer raw16{3, 0x20, 4032, 3024, {}, 0, {}, {}};
    raw16.planes.push_back({{{kRaw, 0, 16}}, {0, 16, 8064, 4032, 3024, 8064 * 3024, 1, 1}});
    raw16.allocationSize = 8064 * 3024;
    raw16.fdSizes = {static_cast<size_t>(raw16.allocationSize)};
    f.buffers[3] = raw16;
    // BLOB of 1 MiB (JPEG): width = bytes, height 1.
    Buffer blob{4, 0x21, 1 << 20, 1, {}, 0, {}, {}};
    blob.planes.push_back({{{kRaw, 0, 8}}, {0, 8, 1 << 20, 1 << 20, 1, 1 << 20, 1, 1}});
    blob.allocationSize = 1 << 20;
    blob.fdSizes = {1 << 20};
    f.buffers[4] = blob;
    // RGBA_8888 1080x2400, rows of 1088 pixels.
    Buffer rgba{5, 1, 1080, 2400, {}, 0, {}, {}};
    rgba.planes.push_back({{{8, 0, 8}, {16, 8, 8}, {32, 16, 8}, {64, 24, 8}}, {0, 32, 1088 * 4, 1080, 2400, 1088 * 4 * 2400, 1, 1}});
    rgba.allocationSize = 1088 * 4 * 2400;
    rgba.fdSizes = {static_cast<size_t>(rgba.allocationSize)};
    f.buffers[5] = rgba;
    // RAW10: 5 bytes per 4 samples, no whole-byte sample increment.
    Buffer raw10{6, 0x25, 4032, 3024, {}, 0, {}, {}};
    raw10.planes.push_back({{{kRaw, 0, 10}}, {0, 0, 5040, 4032, 3024, 5040 * 3024, 1, 1}});
    raw10.allocationSize = 5040 * 3024;
    raw10.fdSizes = {static_cast<size_t>(raw10.allocationSize)};
    f.buffers[6] = raw10;
    // A GPU-only AFBC RGBA buffer whose layout has no row pitch.
    Buffer afbc{7, 1, 1080, 2400, {}, 0, {}, {}};
    afbc.planes.push_back({{{8, 0, 8}, {16, 8, 8}, {32, 16, 8}, {64, 24, 8}}, {0, 0, 0, 1088, 2400, 1 << 23, 1, 1}});
    afbc.allocationSize = 1 << 23;
    afbc.fdSizes = {1 << 23};
    f.buffers[7] = afbc;
}

bool readStride(const AIMapper* m, buffer_handle_t b, uint32_t* stride) {
    const int32_t size = m->v5.getStandardMetadata(b, kStride, nullptr, 0);
    if (size <= 0) return false;
    std::vector<uint8_t> v(static_cast<size_t>(size));
    return m->v5.getStandardMetadata(b, kStride, v.data(), v.size()) == size && decodeStandardU32(v, kStride, stride);
}

std::vector<uint8_t> metadata(const AIMapper* m, buffer_handle_t b, int64_t type, int32_t* result) {
    *result = m->v5.getStandardMetadata(b, type, nullptr, 0);
    if (*result <= 0) return {};
    std::vector<uint8_t> v(static_cast<size_t>(*result));
    const int32_t again = m->v5.getStandardMetadata(b, type, v.data(), v.size());
    if (again != *result) *result = -1000;
    return v;
}

bool readInteger(const AIMapper* m, buffer_handle_t b, int64_t type, uint64_t* value) {
    int32_t r = 0;
    std::vector<uint8_t> v = metadata(m, b, type, &r);
    return r > 0 && decodeStandardInteger(v, type, value);
}

struct Dump {
    int begins = 0;
    std::vector<std::pair<std::string, int64_t>> entries;
};
void onBegin(void* context) { ++static_cast<Dump*>(context)->begins; }
void onEntry(void* context, AIMapper_MetadataType type, const void*, size_t) {
    static_cast<Dump*>(context)->entries.push_back({type.name, type.value});
}

void mapperChecks() {
    Fake fake;
    addBuffers(fake);
    setMapperBackendForTest(&fake);
    AIMapper* m = nullptr;
    CHECK(AIMapper_loadIMapper(&m) == AIMAPPER_ERROR_NONE && m && m->version == AIMAPPER_VERSION_5,
          "AIMapper_loadIMapper gives version 5");
    CHECK(ANDROID_HAL_STABLEC_VERSION == AIMAPPER_VERSION_5, "ANDROID_HAL_STABLEC_VERSION is 5");
    const void* const* fn = reinterpret_cast<const void* const*>(&m->v5);
    bool all = true;
    for (size_t i = 0; i < sizeof(m->v5) / sizeof(void*); ++i) all = all && fn[i];
    CHECK(all, "all %zu AIMapper v5 entry points set", sizeof(m->v5) / sizeof(void*));

    std::map<int, buffer_handle_t> h;
    for (auto& [id, b] : fake.buffers) {
        native_handle_t* raw = fake.raw(id);
        buffer_handle_t imported = nullptr;
        const AIMapper_Error e = m->v5.importBuffer(raw, &imported);
        CHECK(e == AIMAPPER_ERROR_NONE && imported && imported != raw, "import format 0x%x", b.format);
        h[id] = imported;
        native_handle_close(raw);
        native_handle_delete(raw);
    }
    buffer_handle_t bad = nullptr;
    native_handle_t* unknown = native_handle_create(0, 1);
    unknown->data[0] = 99;
    CHECK(m->v5.importBuffer(unknown, &bad) == AIMAPPER_ERROR_BAD_BUFFER && !bad, "unknown handle refused");
    native_handle_delete(unknown);

    // Pass-through: every byte of PLANE_LAYOUTS and PIXEL_FORMAT_REQUESTED as gralloc 4 wrote it.
    for (auto& [id, b] : fake.buffers) {
        int32_t r = 0;
        std::vector<uint8_t> planes = metadata(m, h[id], kPlaneLayouts, &r);
        CHECK(r > 0 && planes == encodePlanes(b.planes), "format 0x%x: PLANE_LAYOUTS unchanged (%d bytes)", b.format, r);
        std::vector<uint8_t> format = metadata(m, h[id], kPixelFormatRequested, &r);
        CHECK(r > 0 && format == encodeFormat(b.format), "format 0x%x: PIXEL_FORMAT_REQUESTED unchanged", b.format);
    }

    // A destination too small gets nothing written and the size needed.
    uint8_t small[8];
    memset(small, 0xAB, sizeof(small));
    const int32_t needed = m->v5.getStandardMetadata(h[1], kWidth, small, sizeof(small));
    CHECK(needed > 8 && small[0] == 0xAB, "short destination: size %d returned, nothing written", needed);

    // STRIDE: a uint32_t from the first plane; Arm's byte-stride rule for RAW10; the width without a
    // row pitch (AFBC). The allocator returns the same value for the same buffer.
    const std::map<int, uint32_t> strides = {{1, 1984}, {2, 1920}, {3, 4032}, {4, 1 << 20}, {5, 1088}, {6, 5040},
                                             {7, 1080}};
    const int32_t strideSize = 8 + static_cast<int32_t>(strlen(kStandardName)) + 8 + 4;
    for (const auto& [id, expected] : strides) {
        uint32_t stride = 0;
        CHECK(m->v5.getStandardMetadata(h[id], kStride, nullptr, 0) == strideSize && readStride(m, h[id], &stride) &&
                  stride == expected,
              "format 0x%x: STRIDE %u, 4-byte value (expected %u)", fake.buffers[id].format, stride, expected);
        native_handle_t* r = fake.raw(id);
        const uint32_t allocated = allocationStride(&fake, r, 77);
        CHECK(allocated == stride, "format 0x%x: the allocator returns the same stride (%u)", fake.buffers[id].format,
              allocated);
        native_handle_close(r);
        native_handle_delete(r);
    }
    native_handle_t* stranger = native_handle_create(0, 1);
    stranger->data[0] = 99;
    CHECK(allocationStride(&fake, stranger, 77) == 77, "allocator: Arm's stride kept when the buffer cannot be imported");
    native_handle_delete(stranger);
    AIMapper_MetadataType strideType{kStandardName, kStride};
    CHECK(m->v5.getMetadata(h[3], strideType, nullptr, 0) == m->v5.getStandardMetadata(h[3], kStride, nullptr, 0),
          "getMetadata with the standard name goes through getStandardMetadata");

    // ALLOCATION_SIZE: the luma DMA-BUF for NV12M, unchanged elsewhere.
    uint64_t size = 0;
    CHECK(readInteger(m, h[2], kAllocationSize, &size) && size == 1920 * 1088,
          "NV12M: ALLOCATION_SIZE %llu = luma DMA-BUF", static_cast<unsigned long long>(size));
    for (int id : {1, 3, 4, 5}) {
        CHECK(readInteger(m, h[id], kAllocationSize, &size) && size == fake.buffers[id].allocationSize,
              "format 0x%x: ALLOCATION_SIZE %llu unchanged", fake.buffers[id].format, static_cast<unsigned long long>(size));
    }

    // A raw handle never imported here: a temporary import, freed afterwards.
    native_handle_t* raw = fake.raw(3);
    const int importsBefore = fake.imports, freesBefore = fake.frees;
    uint64_t width = 0;
    CHECK(readInteger(m, raw, kWidth, &width) && width == 4032, "raw handle: WIDTH %llu through a temporary import",
          static_cast<unsigned long long>(width));
    CHECK(fake.imports - importsBefore == fake.frees - freesBefore && fake.imports > importsBefore,
          "raw handle: every temporary import freed (%d imports)", fake.imports - importsBefore);
    int32_t dataspace = 0x8C20000;
    MetadataWriter w;
    w.standardHeader(kDataspace);
    std::vector<uint8_t> ds = w.bytes();
    ds.insert(ds.end(), reinterpret_cast<uint8_t*>(&dataspace), reinterpret_cast<uint8_t*>(&dataspace) + 4);
    CHECK(m->v5.setStandardMetadata(raw, kDataspace, ds.data(), ds.size()) == AIMAPPER_ERROR_NONE,
          "raw handle: DATASPACE set");
    int32_t r = 0;
    CHECK(metadata(m, h[3], kDataspace, &r) == ds, "DATASPACE set on the raw handle seen on the imported one");
    CHECK(m->v5.setStandardMetadata(h[3], kWidth, ds.data(), ds.size()) == AIMAPPER_ERROR_UNSUPPORTED,
          "WIDTH not settable (Arm's answer kept)");
    native_handle_close(raw);
    native_handle_delete(raw);

    // Vendor metadata passes through by name.
    std::vector<uint8_t> armBytes = {1, 2, 3, 4};
    fake.buffers[1].settable[{"arm.graphics.ArmMetadataType", 1}] = armBytes;
    AIMapper_MetadataType arm{"arm.graphics.ArmMetadataType", 1};
    uint8_t armOut[4] = {};
    CHECK(m->v5.getMetadata(h[1], arm, armOut, sizeof(armOut)) == 4 && !memcmp(armOut, armBytes.data(), 4),
          "vendor metadata by name");

    // lock: the whole buffer for an all-zero region; the acquire fence is always closed.
    int p[2];
    if (pipe(p) != 0) abort();
    close(p[1]);
    void* data = nullptr;
    CHECK(m->v5.lock(h[1], 3, ARect{0, 0, 0, 0}, p[0], &data) == AIMAPPER_ERROR_NONE && data,
          "lock with an all-zero region");
    CHECK(fake.lockLeft == 0 && fake.lockTop == 0 && fake.lockWidth == 1920 && fake.lockHeight == 1080,
          "all-zero region locks 0,0 1920x1080 (got %d,%d %dx%d)", fake.lockLeft, fake.lockTop, fake.lockWidth,
          fake.lockHeight);
    CHECK(fake.lockFenceOpen && !isOpen(p[0]), "acquire fence open during the lock, closed after");
    if (pipe(p) != 0) abort();
    close(p[1]);
    CHECK(m->v5.lock(h[1], 3, ARect{10, 20, 110, 70}, p[0], &data) == AIMAPPER_ERROR_NONE &&
              fake.lockLeft == 10 && fake.lockTop == 20 && fake.lockWidth == 100 && fake.lockHeight == 50,
          "region 10,20-110,70 locks 10,20 100x50");
    CHECK(!isOpen(p[0]), "fence closed after a region lock");
    if (pipe(p) != 0) abort();
    close(p[1]);
    CHECK(m->v5.lock(h[1], 3, ARect{50, 0, 10, 10}, p[0], &data) == AIMAPPER_ERROR_BAD_VALUE && !isOpen(p[0]),
          "inverted region: BAD_VALUE, fence closed");
    if (pipe(p) != 0) abort();
    close(p[1]);
    CHECK(m->v5.lock(h[1], 0x100, ARect{0, 0, 0, 0}, p[0], &data) == AIMAPPER_ERROR_BAD_VALUE && !isOpen(p[0]),
          "usage without CPU bits: Arm's BAD_VALUE, fence closed");
    int release = -2;
    CHECK(m->v5.unlock(h[1], &release) == AIMAPPER_ERROR_NONE && release == fake.lastReleaseFence && isOpen(release),
          "unlock hands over the release fence");
    close(release);
    CHECK(m->v5.flushLockedBuffer(h[1]) == AIMAPPER_ERROR_NONE && !isOpen(fake.lastFlushFence),
          "flush waits for its fence and closes it");
    CHECK(m->v5.rereadLockedBuffer(h[1]) == AIMAPPER_ERROR_NONE, "reread");

    uint32_t fds = 0, ints = 0;
    CHECK(m->v5.getTransportSize(h[2], &fds, &ints) == AIMAPPER_ERROR_NONE && fds == 2 && ints == 1,
          "transport size of NV12M: 2 fds, 1 int");
    void* region = nullptr;
    uint64_t regionSize = 0;
    CHECK(m->v5.getReservedRegion(h[1], &region, &regionSize) == AIMAPPER_ERROR_NONE && region == fake.reserved &&
              regionSize == sizeof(fake.reserved),
          "reserved region");

    // The supported list: static, with STRIDE added, names and descriptions kept.
    const AIMapper_MetadataTypeDescription* list = nullptr;
    const AIMapper_MetadataTypeDescription* again = nullptr;
    size_t count = 0, count2 = 0;
    CHECK(m->v5.listSupportedMetadataTypes(&list, &count) == AIMAPPER_ERROR_NONE &&
              m->v5.listSupportedMetadataTypes(&again, &count2) == AIMAPPER_ERROR_NONE && list == again &&
              count == count2 && count == 10,
          "supported list stable across calls (%zu types)", count);
    bool stride = false, vendor = false;
    for (size_t i = 0; i < count; ++i) {
        if (!strcmp(list[i].metadataType.name, kStandardName) && list[i].metadataType.value == kStride)
            stride = list[i].isGettable && !list[i].isSettable;
        if (!strcmp(list[i].metadataType.name, "arm.graphics.ArmMetadataType"))
            vendor = list[i].description && !strcmp(list[i].description, "plane fds");
    }
    CHECK(stride, "STRIDE listed as gettable");
    CHECK(vendor, "vendor type keeps its description");

    Dump dump;
    CHECK(m->v5.dumpBuffer(h[5], onEntry, &dump) == AIMAPPER_ERROR_NONE && dump.entries.size() == 2 &&
              dump.entries[0].second == kWidth,
          "dumpBuffer reports each entry");
    Dump everything;
    CHECK(m->v5.dumpAllBuffers(onBegin, onEntry, &everything) == AIMAPPER_ERROR_NONE && everything.begins == 7 &&
              everything.entries.size() == 14,
          "dumpAllBuffers: one begin per imported buffer (%d)", everything.begins);

    // Free: every import released; a second free fails.
    bool freed = true;
    for (auto& [id, b] : h) freed = freed && m->v5.freeBuffer(b) == AIMAPPER_ERROR_NONE;
    CHECK(freed && fake.imported.empty() && fake.imports == fake.frees, "every buffer freed (%d imports, %d frees)",
          fake.imports, fake.frees);
    CHECK(m->v5.freeBuffer(h[1]) == AIMAPPER_ERROR_BAD_BUFFER, "double free refused");
    setMapperBackendForTest(nullptr);
}

void allocatorChecks() {
    int8_t name[128] = {};
    memcpy(name, "SurfaceView[Camera]", 19);
    Request r;
    r.name = name;
    r.nameSize = sizeof(name);
    r.width = 1920;
    r.height = 1080;
    r.layerCount = 1;
    r.format = 0x23;
    r.usage = 0x300;
    DescriptorInfo d;
    CHECK(toDescriptorInfo(r, false, &d) == Failure::kNone && d.name == "SurfaceView[Camera]" && d.width == 1920 &&
              d.height == 1080 && d.layerCount == 1 && d.format == 0x23 && d.usage == 0x300 && d.reservedSize == 0,
          "descriptor fields and NUL-terminated name");
    int8_t full[128];
    memset(full, 'a', sizeof(full));
    r.name = full;
    CHECK(toDescriptorInfo(r, false, &d) == Failure::kNone && d.name.size() == 128, "128-byte name without NUL kept");
    r.name = name;
    CHECK(toDescriptorInfo(r, true, &d) == Failure::kNone && d.usage == (0x300 | kMaliNoAfbcUsage),
          "GPU-only usage gets NO_AFBC when the switch is on");
    for (int64_t usage : {0x303LL, 0xb00LL, 0x20300LL, 0x10300LL}) {
        r.usage = usage;
        CHECK(toDescriptorInfo(r, true, &d) == Failure::kNone && d.usage == static_cast<uint64_t>(usage),
              "usage 0x%llx not GPU-only: unchanged", static_cast<long long>(usage));
    }
    r.usage = 0x300;
    CHECK(toDescriptorInfo(r, false, &d) == Failure::kNone && d.usage == 0x300, "switch off: usage unchanged");
    Request bad = r;
    bad.width = 0;
    CHECK(toDescriptorInfo(bad, false, &d) == Failure::kBadDescriptor, "zero width: BAD_DESCRIPTOR");
    bad = r;
    bad.layerCount = 0;
    CHECK(toDescriptorInfo(bad, false, &d) == Failure::kBadDescriptor, "zero layers: BAD_DESCRIPTOR");
    bad = r;
    bad.reservedSize = -1;
    CHECK(toDescriptorInfo(bad, false, &d) == Failure::kBadDescriptor, "negative reserved size: BAD_DESCRIPTOR");
    bad = r;
    bad.additionalOptions = 1;
    CHECK(toDescriptorInfo(bad, false, &d) == Failure::kUnsupported, "additional options: UNSUPPORTED");
    CHECK(failureOf(kNone) == Failure::kNone && failureOf(kBadDescriptor) == Failure::kBadDescriptor &&
              failureOf(kBadValue) == Failure::kBadDescriptor && failureOf(kUnsupported) == Failure::kUnsupported &&
              failureOf(kNoResources) == Failure::kNoResources && failureOf(kBadBuffer) == Failure::kNoResources,
          "gralloc 4 errors to allocation failures");
}

}  // namespace

int main() {
    printf("-- Stable-C mapper over gralloc 4\n");
    mapperChecks();
    printf("-- allocator requests\n");
    allocatorChecks();
    printf("%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
