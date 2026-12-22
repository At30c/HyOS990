// HyOS990: the photo JPEG on the Exynos hardware encoder (src/hwjpeg.h) instead of the CPU.
//
// The photo graphs end in rodin's swjpegencode plugin, whose mialgo::JpegCompressor (the camera
// HAL JpegCompressor pattern) compresses the frame with libjpeg-turbo 2.1.5.1: jpeg_set_quality
// with force_baseline, YCbCr 4:2:0 raw data (raw_data_in, luma 2x2, chroma 1x1), jpeg_start_compress,
// the EXIF block as APP1 and the ICC profile as APP2 through jpeg_write_marker, then one
// jpeg_write_raw_data call per 16 luma rows (driven by next_scanline) and jpeg_finish_compress.
// The executable comes first in the linker's global group (like the GraphicBufferMapper entry
// points of mapper_compat.cpp), so the libjpeg entry points defined and exported here are the ones
// every library of the process binds to:
// - jpeg_start_compress runs libjpeg's (which writes the SOI, the JFIF APP0 and nothing else yet),
//   then takes the compression for the hardware when it fits (4:2:0 raw data, 8-bit, one sequential
//   Huffman scan, no restart markers, standard table assignment, a photo-sized even image, the
//   hardware not turned off);
// - jpeg_write_raw_data copies the rows into an I420 image and moves next_scanline on, as libjpeg
//   does; the markers the plugin writes meanwhile go through libjpeg into the destination;
// - jpeg_finish_compress hands the image and libjpeg's own quantization tables (zig-zag) to the
//   hardware, appends the hardware stream after its SOI to the destination (tables, frame, scan,
//   EOI) and ends the compression as libjpeg does (term_destination, then jpeg_abort_compress).
// When the hardware fails or anything is off the usual path, the rows go to libjpeg after all, so
// the photo is always encoded. With /data/vendor/camera/hyos_jpeg_software present, libjpeg does
// all the work (the A/B switch of the device test). By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosJpeg"

#include <dlfcn.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>

#include <jpeglib.h>
#include <log/log.h>

#include "../src/hwjpeg.h"
#include "../src/jpeg_stream.h"

// The layout rodin's swjpegencode was built with: jpeg_CreateCompress(cinfo, 62, 520), comp_info at
// 88 (components of 96 bytes), raw_data_in at 256, next_scanline at 304 (its disassembly).
static_assert(JPEG_LIB_VERSION == 62, "libjpeg API 6b of the vendor libjpeg-turbo");
static_assert(sizeof(jpeg_compress_struct) == 520, "jpeg_compress_struct size");
static_assert(sizeof(jpeg_component_info) == 96, "jpeg_component_info size");
static_assert(__builtin_offsetof(jpeg_compress_struct, comp_info) == 88, "comp_info offset");
static_assert(__builtin_offsetof(jpeg_compress_struct, raw_data_in) == 256, "raw_data_in offset");
static_assert(__builtin_offsetof(jpeg_compress_struct, next_scanline) == 304, "next_scanline offset");

namespace {

// jpegint.h: the compressor is between jpeg_start_compress and the end of raw data.
constexpr int kStateRawOk = 102;
constexpr uint64_t kMinPixels = 1000000;  // smaller images (thumbnails) stay on libjpeg
constexpr char kSoftwareSwitch[] = "/data/vendor/camera/hyos_jpeg_software";
constexpr size_t kPage = 4096;
constexpr size_t kMaxEncodes = 8;

struct Real {
    void (*start)(j_compress_ptr, boolean) = nullptr;
    JDIMENSION (*writeRaw)(j_compress_ptr, JSAMPIMAGE, JDIMENSION) = nullptr;
    void (*finish)(j_compress_ptr) = nullptr;
    void (*abortCompress)(j_compress_ptr) = nullptr;
    void (*destroy)(j_compress_ptr) = nullptr;
};

// libjpeg's own definitions (the library the caller already loaded, by its SONAME).
const Real& real() {
    static const Real r = [] {
        Real x;
        void* handle = dlopen("libjpeg.so", RTLD_NOW | RTLD_NOLOAD);
        if (handle == nullptr) handle = dlopen("libjpeg.so", RTLD_NOW);
        if (handle != nullptr) {
            x.start = reinterpret_cast<decltype(x.start)>(dlsym(handle, "jpeg_start_compress"));
            x.writeRaw = reinterpret_cast<decltype(x.writeRaw)>(dlsym(handle, "jpeg_write_raw_data"));
            x.finish = reinterpret_cast<decltype(x.finish)>(dlsym(handle, "jpeg_finish_compress"));
            x.abortCompress = reinterpret_cast<decltype(x.abortCompress)>(dlsym(handle, "jpeg_abort_compress"));
            x.destroy = reinterpret_cast<decltype(x.destroy)>(dlsym(handle, "jpeg_destroy_compress"));
        }
        if (!x.start || !x.writeRaw || !x.finish || !x.abortCompress || !x.destroy) {
            ALOGE("libjpeg.so entry points not found: %s", dlerror());
            abort();  // nothing to forward to: no JPEG could be written at all
        }
        return x;
    }();
    return r;
}

double nowMs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

size_t pageAlign(size_t bytes) { return (bytes + kPage - 1) & ~(kPage - 1); }

struct Mapping {
    uint8_t* data = nullptr;
    size_t bytes = 0;
    explicit Mapping(size_t size) {
        bytes = pageAlign(size);
        void* p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) bytes = 0;
        else data = static_cast<uint8_t*>(p);
    }
    ~Mapping() {
        if (data != nullptr) munmap(data, bytes);
    }
    Mapping(const Mapping&) = delete;
    Mapping& operator=(const Mapping&) = delete;
};

// One compression taken for the hardware: its I420 image, filled row group by row group.
struct Encode {
    j_compress_ptr cinfo = nullptr;
    uint32_t width = 0, height = 0;
    std::unique_ptr<Mapping> yuv;
    JDIMENSION rows = 0;  // luma rows received (the next_scanline we keep)
    double begin = 0, copying = 0;

    uint8_t* luma() const { return yuv->data; }
    uint8_t* cb() const { return yuv->data + static_cast<size_t>(width) * height; }
    uint8_t* cr() const { return cb() + static_cast<size_t>(width / 2) * (height / 2); }
};

std::mutex gLock;
std::vector<std::unique_ptr<Encode>> gEncodes;
std::atomic<int> gActive{0};  // gEncodes.size(), read without the lock on the common path
std::atomic<bool> gDeviceMissing{false};
std::atomic<int> gNotes{0};
constexpr int kNoteLogs = 20;

#define JPEG_NOTE(...)                                          \
    do {                                                        \
        if (gNotes.fetch_add(1) < kNoteLogs) ALOGW(__VA_ARGS__); \
    } while (0)

std::unique_ptr<Encode> take(j_compress_ptr cinfo) {
    if (gActive.load(std::memory_order_acquire) == 0) return nullptr;
    std::lock_guard lock(gLock);
    for (auto it = gEncodes.begin(); it != gEncodes.end(); ++it) {
        if ((*it)->cinfo == cinfo) {
            std::unique_ptr<Encode> e = std::move(*it);
            gEncodes.erase(it);
            gActive.store(static_cast<int>(gEncodes.size()), std::memory_order_release);
            return e;
        }
    }
    return nullptr;
}

Encode* find(j_compress_ptr cinfo) {
    if (gActive.load(std::memory_order_acquire) == 0) return nullptr;
    std::lock_guard lock(gLock);
    for (auto& e : gEncodes)
        if (e->cinfo == cinfo) return e.get();
    return nullptr;
}

// False when kMaxEncodes compressions are under way: this one then stays on libjpeg. Entries left
// by callers that never finished nor destroyed their compression are dropped after 30 s.
bool keep(std::unique_ptr<Encode> e) {
    std::lock_guard lock(gLock);
    const double now = nowMs();
    for (auto it = gEncodes.begin(); it != gEncodes.end();)
        it = now - (*it)->begin > 30000 ? gEncodes.erase(it) : it + 1;
    if (gEncodes.size() >= kMaxEncodes) return false;
    gEncodes.push_back(std::move(e));
    gActive.store(static_cast<int>(gEncodes.size()), std::memory_order_release);
    return true;
}

// Why a compression stays on libjpeg (nullptr: the hardware can take it).
const char* refusal(j_compress_ptr c) {
    if (!c->raw_data_in) return "not raw data";
    if (c->global_state != kStateRawOk) return "state";
    if (c->num_components != 3 || c->jpeg_color_space != JCS_YCbCr) return "not YCbCr";
    if (c->data_precision != 8) return "not 8-bit";
    if (c->progressive_mode || c->arith_code || c->scan_info != nullptr) return "not one sequential Huffman scan";
    if (c->restart_interval != 0 || c->restart_in_rows != 0) return "restart markers";
    if (c->CCIR601_sampling) return "CCIR601 sampling";
    const jpeg_component_info* comp = c->comp_info;
    if (comp[0].h_samp_factor != 2 || comp[0].v_samp_factor != 2 || comp[1].h_samp_factor != 1 ||
        comp[1].v_samp_factor != 1 || comp[2].h_samp_factor != 1 || comp[2].v_samp_factor != 1 ||
        c->max_v_samp_factor != 2 || c->max_h_samp_factor != 2)
        return "not 4:2:0";
    if (comp[0].quant_tbl_no != 0 || comp[1].quant_tbl_no != 1 || comp[2].quant_tbl_no != 1) return "table assignment";
    if (c->quant_tbl_ptrs[0] == nullptr || c->quant_tbl_ptrs[1] == nullptr) return "no tables";
    uint8_t zigzag[64];
    if (!hyos::jpegstream::toZigzag(c->quant_tbl_ptrs[0]->quantval, zigzag) ||
        !hyos::jpegstream::toZigzag(c->quant_tbl_ptrs[1]->quantval, zigzag))
        return "table values";
    if (!hyos::smfc::sizeSupported(c->image_width, c->image_height)) return "size";
    if (static_cast<uint64_t>(c->image_width) * c->image_height < kMinPixels) return "small";
    return nullptr;
}

// Writes bytes through the caller's destination manager (memory or its own).
bool emit(j_compress_ptr c, const uint8_t* p, size_t n) {
    jpeg_destination_mgr* d = c->dest;
    while (n > 0) {
        if (d->free_in_buffer == 0 && !d->empty_output_buffer(c)) return false;  // suspending destination
        const size_t k = n < d->free_in_buffer ? n : d->free_in_buffer;
        memcpy(d->next_output_byte, p, k);
        d->next_output_byte += k;
        d->free_in_buffer -= k;
        p += k;
        n -= k;
    }
    return true;
}

// The rows of the image to libjpeg after all, from the first one, then libjpeg's own finish.
void softwareFinish(Encode& e, j_compress_ptr c) {
    const Real& lib = real();
    c->next_scanline = 0;
    JSAMPROW y[16], u[8], v[8];
    JSAMPARRAY planes[3] = {y, u, v};
    const uint32_t cw = e.width / 2, ch = e.height / 2;
    for (uint32_t row = 0; row < e.height; row += 16) {
        for (uint32_t i = 0; i < 16; ++i) {
            const uint32_t r = row + i < e.height ? row + i : e.height - 1;
            y[i] = e.luma() + static_cast<size_t>(r) * e.width;
        }
        for (uint32_t i = 0; i < 8; ++i) {
            const uint32_t r = row / 2 + i < ch ? row / 2 + i : ch - 1;
            u[i] = e.cb() + static_cast<size_t>(r) * cw;
            v[i] = e.cr() + static_cast<size_t>(r) * cw;
        }
        lib.writeRaw(c, planes, 16);
    }
    lib.finish(c);
}

}  // namespace

extern "C" {

__attribute__((visibility("default"))) void jpeg_start_compress(j_compress_ptr cinfo, boolean write_all_tables) {
    std::unique_ptr<Encode> stale = take(cinfo);  // a compression started again without finishing
    stale.reset();
    real().start(cinfo, write_all_tables);
    if (gDeviceMissing.load() || access(kSoftwareSwitch, F_OK) == 0) return;
    if (const char* why = refusal(cinfo)) {
        if (static_cast<uint64_t>(cinfo->image_width) * cinfo->image_height >= kMinPixels)
            JPEG_NOTE("%ux%u stays on libjpeg: %s", cinfo->image_width, cinfo->image_height, why);
        return;
    }
    auto e = std::make_unique<Encode>();
    e->cinfo = cinfo;
    e->width = cinfo->image_width;
    e->height = cinfo->image_height;
    e->begin = nowMs();
    // Slack after the image: the software fallback hands libjpeg whole 8-sample blocks, which may
    // read past the last row of an image whose chroma width is not a multiple of 8.
    e->yuv = std::make_unique<Mapping>(static_cast<size_t>(e->width) * e->height * 3 / 2 + 64 * 1024);
    if (e->yuv->data == nullptr) {
        JPEG_NOTE("%ux%u stays on libjpeg: no memory for the image", e->width, e->height);
        return;
    }
    if (!keep(std::move(e))) JPEG_NOTE("%ux%u stays on libjpeg: too many compressions at once", cinfo->image_width,
                                       cinfo->image_height);
}

__attribute__((visibility("default"))) JDIMENSION jpeg_write_raw_data(j_compress_ptr cinfo, JSAMPIMAGE data,
                                                                      JDIMENSION num_lines) {
    Encode* e = find(cinfo);
    if (e == nullptr) return real().writeRaw(cinfo, data, num_lines);
    constexpr JDIMENSION kGroup = 16;  // max_v_samp_factor * DCTSIZE
    if (cinfo->global_state != kStateRawOk || num_lines < kGroup || cinfo->next_scanline != e->rows ||
        cinfo->next_scanline >= cinfo->image_height) {
        // Off the usual path: everything received so far, then this call, to libjpeg, which also
        // reports any misuse the way it always does.
        JPEG_NOTE("%ux%u back to libjpeg at row %u (%u lines)", e->width, e->height, cinfo->next_scanline, num_lines);
        std::unique_ptr<Encode> own = take(cinfo);
        const Real& lib = real();
        const JDIMENSION received = own->rows;
        cinfo->next_scanline = 0;
        JSAMPROW y[16], u[8], v[8];
        JSAMPARRAY planes[3] = {y, u, v};
        const uint32_t cw = own->width / 2;
        for (JDIMENSION row = 0; row < received; row += kGroup) {
            for (uint32_t i = 0; i < 16; ++i) {
                const uint32_t r = row + i < own->height ? row + i : own->height - 1;
                y[i] = own->luma() + static_cast<size_t>(r) * own->width;
            }
            for (uint32_t i = 0; i < 8; ++i) {
                const uint32_t r = row / 2 + i < own->height / 2 ? row / 2 + i : own->height / 2 - 1;
                u[i] = own->cb() + static_cast<size_t>(r) * cw;
                v[i] = own->cr() + static_cast<size_t>(r) * cw;
            }
            lib.writeRaw(cinfo, planes, kGroup);
        }
        return lib.writeRaw(cinfo, data, num_lines);
    }
    if (cinfo->progress != nullptr) {
        cinfo->progress->pass_counter = static_cast<long>(cinfo->next_scanline);
        cinfo->progress->pass_limit = static_cast<long>(cinfo->image_height);
        cinfo->progress->progress_monitor(reinterpret_cast<j_common_ptr>(cinfo));
    }
    const double t0 = nowMs();
    const uint32_t row = cinfo->next_scanline;
    const uint32_t lumaRows = row + kGroup <= e->height ? kGroup : e->height - row;
    for (uint32_t i = 0; i < lumaRows; ++i)
        memcpy(e->luma() + static_cast<size_t>(row + i) * e->width, data[0][i], e->width);
    const uint32_t cw = e->width / 2, crow = row / 2, chromaRows = (lumaRows + 1) / 2;
    for (uint32_t i = 0; i < chromaRows; ++i) {
        memcpy(e->cb() + static_cast<size_t>(crow + i) * cw, data[1][i], cw);
        memcpy(e->cr() + static_cast<size_t>(crow + i) * cw, data[2][i], cw);
    }
    e->copying += nowMs() - t0;
    e->rows += kGroup;
    cinfo->next_scanline += kGroup;
    return kGroup;
}

__attribute__((visibility("default"))) void jpeg_finish_compress(j_compress_ptr cinfo) {
    std::unique_ptr<Encode> e = take(cinfo);
    if (!e) {
        real().finish(cinfo);
        return;
    }
    if (cinfo->global_state != kStateRawOk || cinfo->next_scanline < cinfo->image_height) {
        softwareFinish(*e, cinfo);  // libjpeg reports the missing rows as it always does
        return;
    }
    hyos::smfc::Request request;
    request.yuv = e->yuv->data;
    request.yuvBytes = e->yuv->bytes;
    request.width = e->width;
    request.height = e->height;
    hyos::jpegstream::toZigzag(cinfo->quant_tbl_ptrs[0]->quantval, request.qtables[0]);
    hyos::jpegstream::toZigzag(cinfo->quant_tbl_ptrs[1]->quantval, request.qtables[1]);
    Mapping out(hyos::smfc::outputBytes(e->width, e->height));
    const double t0 = nowMs();
    size_t length = 0;
    if (out.data != nullptr) {
        request.out = out.data;
        request.outBytes = out.bytes;
        length = hyos::smfc::encode(request);
    }
    const double t1 = nowMs();
    hyos::jpegstream::Body body;
    if (length == 0 || !hyos::jpegstream::findBody(out.data, length, &body) || body.width != e->width ||
        body.height != e->height || body.components != 3) {
        if (length != 0) JPEG_NOTE("%ux%u: the hardware stream is not a baseline JPEG of the image", e->width, e->height);
        if (length == 0 && access("/dev/video12", F_OK) != 0) gDeviceMissing.store(true);
        const double s0 = nowMs();
        softwareFinish(*e, cinfo);
        ALOGI("%ux%u on libjpeg after the hardware failed: %.1f ms", e->width, e->height, nowMs() - s0);
        return;
    }
    if (!emit(cinfo, out.data + body.begin, body.end - body.begin)) {
        // A suspending destination: libjpeg's finish refuses it too (JERR_CANT_SUSPEND).
        JPEG_NOTE("%ux%u: the destination suspended", e->width, e->height);
    }
    cinfo->dest->term_destination(cinfo);
    real().abortCompress(cinfo);  // what jpeg_finish_compress does after the EOI: back to the start state
    ALOGI("%ux%u, luma DC step %u: hardware stream of %zu bytes in %.1f ms (rows copied in %.1f ms, %.1f ms since start)",
          e->width, e->height, request.qtables[0][0], body.end - body.begin, t1 - t0, e->copying,
          nowMs() - e->begin);
}

__attribute__((visibility("default"))) void jpeg_abort_compress(j_compress_ptr cinfo) {
    take(cinfo).reset();
    real().abortCompress(cinfo);
}

__attribute__((visibility("default"))) void jpeg_destroy_compress(j_compress_ptr cinfo) {
    take(cinfo).reset();
    real().destroy(cinfo);
}

}  // extern "C"
