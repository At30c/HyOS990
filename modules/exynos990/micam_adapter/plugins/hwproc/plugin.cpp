// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: com.xiaomi.plugin.hwproc for the Exynos MIVI stack. rodin's hwproc hands its nodes to
// the MediaTek post-processing provider (ISP reprocess); this one runs the multi-frame noise
// reduction on the CPU (mfnr.cpp) for the MfnrInstance nodes of the photo graphs, which
// scripts/micam_graphs.pl keeps while it bypasses the RAW and BSS nodes (the reference choice is
// part of the merge here). A YUV HDR burst (xiaomi.hyos990.hdrGain in its frames' metadata, the adapter's
// "hdr ... yuv") gets its light back after the merge (yuvtone.h). A RAW16 input is developed instead (raw2yuv.h, docs/micam-raw2yuv.md):
// into YUV on the GPU (the CPU when OpenCL is missing) when the output port is YUV, the Raw2Yuv
// nodes, or copied when the output is RAW16 too, the Raw2Raw nodes (rodin's MediaTek RAW-domain
// steps). The development reads the frame's result metadata the engine attaches to the input
// (colour gains and transform, lens shading map, colour filter arrangement, black and white
// level). Every request is logged (ports, image count, format, size, stride); with
// /data/vendor/camera/hyos_hwproc_dump present the input and output frames are written next to it,
// for tuning off the device.
//
// The plugin ABI is the one of rodin's engine (libmialgoengine, PluginWraper base, no RTTI), from
// the binary analysis in docs/micam-adapter.md: the vtable slots, the 88-byte MiaNodeInterface,
// ProcessRequestInfo (input and output std::map<uint32_t, std::vector<ImageParams>>) and the
// 224-byte ImageParams. By At30c, GPL-3.0-or-later.
#include <android/log.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <system/camera_metadata.h>

#include "../../src/hwgdc.h"
#include "mfnr.h"
#include "raw2yuv.h"
#include "rawmerge.h"
#include "rawsr.h"
#include "yuvtone.h"

#define LOG_TAG "HyosHwproc"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

// ---- rodin engine ABI ---------------------------------------------------------------------------

// libcom.xiaomi.pluginutils.so (rodin vendor): the provider registry and the provider constants.
namespace mialgo2 {
class Provider;
class ProviderManager {
public:
    bool add(Provider* provider);
};
}  // namespace mialgo2
struct PluginWraperProvider {
    static const std::string PLUMA_PROVIDER_TYPE;
    static const unsigned int PLUMA_INTERFACE_VERSION;
};

// MiMetadata (libcom.xiaomi.metadatautils, rodin vendor): only the two find overloads; the entry
// is the one of micam_adapter/abi.h (type: the camera_metadata TYPE_* value).
struct MiEntry {
    uint32_t tag;
    uint32_t reserved4;
    int32_t type;
    uint32_t reserved12;
    size_t count;
    const void* data;
};
class MiMetadata {
public:
    MiEntry find(unsigned int tag) const;
    MiEntry find(const char* name) const;
};

namespace {

// ImageParams: 224 bytes (the engine's vector<ImageParams> steps by 224). Known fields: format@0,
// width@4, height@8, stride@40, scanline@44, the logical camera's metadata
// std::shared_ptr<MiMetadata>@48 and the physical camera's @64, numberOfPlanes@96, plane fds
// int[]@100, plane addresses uint8_t*[]@112.
struct ImageParams {
    alignas(8) uint8_t raw[224];
};
static_assert(sizeof(ImageParams) == 224);

template <typename T>
T field(const ImageParams& p, size_t offset) {
    T v;
    std::memcpy(&v, p.raw + offset, sizeof v);
    return v;
}

using PortMap = std::map<uint32_t, std::vector<ImageParams>>;

struct ProcessRequestInfo {
    PortMap inputBuffersMap;   // @0
    PortMap outputBuffersMap;  // @24
    // frame number, metadata: not decoded.
};
static_assert(sizeof(PortMap) == 24);

// mialgo2::MiImageBuffer (libcom.xiaomi.pluginutils): what slot 19 fills.
struct MiImageBuffer {
    uint32_t format;     // 0
    uint32_t width;      // 4
    uint32_t height;     // 8
    uint32_t stride;     // 12
    uint32_t scanline;   // 16
    uint32_t numberOfPlanes;  // 20
    uint8_t* plane[3];   // 24
    int fd[7];           // 48
    uint32_t field76;    // 76
};

// MiaNodeInterface: the owner node, then function pointers taking it first (88 bytes).
struct MiaNodeInterface {
    void* owner;
    void* fn[10];
};
static_assert(sizeof(MiaNodeInterface) == 88);

// ---- image helpers ------------------------------------------------------------------------------

struct Frame {
    uint32_t format = 0;
    hyos::mfnr::Image image;
    float hdrGain = 0.0f;  // xiaomi.hyos990.hdrGain of a YUV HDR burst frame (the adapter's "hdr ... yuv")
    int fd = -1;            // the DMA-BUF of the image (-1 for a copy): the GDC warp needs it
    std::vector<uint8_t> copy;  // set when the frame was copied (one image per call)
};

bool toImage(const ImageParams& p, hyos::mfnr::Image* out) {
    uint32_t width = field<uint32_t>(p, 4), height = field<uint32_t>(p, 8);
    uint32_t stride = field<uint32_t>(p, 40), scanline = field<uint32_t>(p, 44);
    uint32_t planes = field<uint32_t>(p, 96);
    uint8_t* y = field<uint8_t*>(p, 112);
    uint8_t* uv = planes > 1 ? field<uint8_t*>(p, 120) : nullptr;
    if (!y || !width || !height) return false;
    if (stride < width) stride = width;
    if (scanline < height) scanline = height;
    if (!uv) uv = y + static_cast<size_t>(stride) * scanline;
    *out = {y, uv, static_cast<int>(width), static_cast<int>(height), static_cast<int>(stride), static_cast<int>(stride)};
    return true;
}

void describe(const char* what, uint32_t port, size_t index, const ImageParams& p) {
    LOGI("  %s port %u [%zu]: format %#x %ux%u stride %u scanline %u planes %u fd %d y %p uv %p", what, port, index,
         field<uint32_t>(p, 0), field<uint32_t>(p, 4), field<uint32_t>(p, 8), field<uint32_t>(p, 40),
         field<uint32_t>(p, 44), field<uint32_t>(p, 96), field<int>(p, 100), field<void*>(p, 112), field<void*>(p, 120));
}

const char kDumpTrigger[] = "/data/vendor/camera/hyos_hwproc_dump";
const char kDumpDir[] = "/data/vendor/camera/hwproc";

void dumpImage(const hyos::mfnr::Image& im, const char* tag, int index, long stamp) {
    mkdir(kDumpDir, 0770);
    char path[256];
    snprintf(path, sizeof path, "%s/%ld_%s%d_%dx%d.nv21", kDumpDir, stamp, tag, index, im.width, im.height);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) {
        LOGW("dump %s: %s", path, strerror(errno));
        return;
    }
    bool ok = true;
    for (int y = 0; y < im.height && ok; ++y)
        ok = write(fd, im.y + static_cast<size_t>(y) * im.stride, im.width) == im.width;
    for (int y = 0; y < im.height / 2 && ok; ++y)
        ok = write(fd, im.uv + static_cast<size_t>(y) * im.uvStride, im.width) == im.width;
    close(fd);
    LOGI("dump %s%s", path, ok ? "" : " (short write)");
}

void copyImage(const hyos::mfnr::Image& from, const hyos::mfnr::Image& to) {
    int w = std::min(from.width, to.width), h = std::min(from.height, to.height);
    for (int y = 0; y < h; ++y)
        std::memcpy(to.y + static_cast<size_t>(y) * to.stride, from.y + static_cast<size_t>(y) * from.stride, w);
    for (int y = 0; y < h / 2; ++y)
        std::memcpy(to.uv + static_cast<size_t>(y) * to.uvStride, from.uv + static_cast<size_t>(y) * from.uvStride, w);
}

// The output is written in the input's chroma order, whatever format the output port carries.
// The input frames are YCbCr_420_888 (0x23); the output ports are 0x11 (front) or 0x21 (rear,
// one plane). Before this plugin the same 0x23 frames went to the filter, watermark and
// swjpegencode nodes unchanged, with the right colors. Swapping the chroma for an NV21 output
// port swapped red and blue in the photos (owner's tests, 08/12/2026; the device dumps show the
// output chroma as the input's with U and V exchanged).

Frame copyFrame(const ImageParams& p, const hyos::mfnr::Image& src) {
    Frame f;
    f.format = field<uint32_t>(p, 0);
    size_t luma = static_cast<size_t>(src.width) * src.height;
    f.copy.resize(luma + luma / 2);
    f.image = {f.copy.data(), f.copy.data() + luma, src.width, src.height, src.width, src.width};
    copyImage(src, f.image);
    return f;
}

// ---- RAW16: development (Raw2Yuv nodes) and copy (Raw2Raw nodes) --------------------------------

constexpr uint32_t kFormatRaw16 = 0x20;  // HAL_PIXEL_FORMAT_RAW16

// A RAW16 plane. The stride of the engine's ImageParams is in bytes for RAW16 (MediaTek and
// Android both use the byte stride there); a value below two bytes per sample is taken as samples.
bool toRaw(const ImageParams& p, hyos::raw2yuv::RawImage* out, uint16_t** writable = nullptr) {
    uint32_t width = field<uint32_t>(p, 4), height = field<uint32_t>(p, 8), stride = field<uint32_t>(p, 40);
    uint8_t* data = field<uint8_t*>(p, 112);
    if (!data || width < 2 || height < 2) return false;
    if (stride >= 2 * width) stride /= 2;
    if (stride < width) stride = width;
    *out = {reinterpret_cast<const uint16_t*>(data), static_cast<int>(width & ~1u), static_cast<int>(height & ~1u),
            static_cast<int>(stride)};
    if (writable) *writable = reinterpret_cast<uint16_t*>(data);
    return true;
}

// The values of one metadata entry as floats (byte, int32, float, int64, double, rational).
std::vector<float> values(const MiEntry& e) {
    std::vector<float> v;
    if (!e.data) return v;
    v.reserve(e.count);
    for (size_t i = 0; i < e.count; ++i) {
        switch (e.type) {
            case TYPE_BYTE: v.push_back(static_cast<const uint8_t*>(e.data)[i]); break;
            case TYPE_INT32: v.push_back(static_cast<float>(static_cast<const int32_t*>(e.data)[i])); break;
            case TYPE_FLOAT: v.push_back(static_cast<const float*>(e.data)[i]); break;
            case TYPE_INT64: v.push_back(static_cast<float>(static_cast<const int64_t*>(e.data)[i])); break;
            case TYPE_DOUBLE: v.push_back(static_cast<float>(static_cast<const double*>(e.data)[i])); break;
            case TYPE_RATIONAL: {
                const int32_t* r = static_cast<const int32_t*>(e.data) + 2 * i;
                v.push_back(r[1] ? static_cast<float>(r[0]) / r[1] : 0.0f);
                break;
            }
            default: return {};
        }
    }
    return v;
}

// The metadata the engine attached to a frame: the physical camera's first (the camera that took
// it), then the logical camera's.
struct FrameMetadata {
    const MiMetadata* list[2] = {nullptr, nullptr};

    explicit FrameMetadata(const ImageParams& p) {
        list[0] = field<const MiMetadata*>(p, 64);
        list[1] = field<const MiMetadata*>(p, 48);
    }
    std::vector<float> get(uint32_t tag, size_t minCount = 1) const {
        for (const MiMetadata* m : list) {
            if (!m) continue;
            std::vector<float> v = values(m->find(tag));
            if (v.size() >= minCount) return v;
        }
        return {};
    }
    std::vector<float> get(const char* name, size_t minCount = 1) const {
        for (const MiMetadata* m : list) {
            if (!m) continue;
            std::vector<float> v = values(m->find(name));
            if (v.size() >= minCount) return v;
        }
        return {};
    }
};

// The gain of a YUV HDR burst frame (xiaomi.hyos990.hdrGain, put by the adapter's "hdr ... yuv"): the light
// it lacks; 0 for any other frame.
float hdrGainOf(const ImageParams& p) {
    std::vector<float> v = FrameMetadata(p).get("xiaomi.hyos990.hdrGain");
    return v.empty() ? 0.0f : v[0];
}

// The light of a YUV HDR photo given back to the merged (or copied) output (yuvtone.h).
void toneHdr(const hyos::mfnr::Image& out, float gain, const char* instance) {
    if (!(gain > 1.05f)) return;
    hyos::yuvtone::Frame f;
    f.y = out.y;
    f.uv = out.uv;
    f.width = out.width;
    f.height = out.height;
    f.stride = out.stride;
    f.uvStride = out.uvStride;
    hyos::yuvtone::Options o;
    o.gain = gain;
    hyos::yuvtone::Stats st;
    if (hyos::yuvtone::apply(f, o, &st, 8))
        LOGI("%s: HDR tone, gain %.2f: luma %.1f -> %.1f (grid gain %.2f..%.2f) in %.0f ms", instance, gain, st.meanBefore,
             st.meanAfter, st.minGain, st.maxGain, st.milliseconds);
    else
        LOGW("%s: HDR tone refused (gain %.2f, %dx%d)", instance, gain, out.width, out.height);
}

// The development parameters of one frame. `missing` lists what fell back to a default.
hyos::raw2yuv::Params frameParams(const ImageParams& p, int width, int height, std::string* missing) {
    hyos::raw2yuv::Params params;
    FrameMetadata meta(p);
    auto note = [missing](const char* what) {
        if (!missing->empty()) *missing += ", ";
        *missing += what;
    };
    std::vector<float> v = meta.get(ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT);
    if (v.empty()) v = meta.get("xiaomi.sensorinfo.colorFilterArrangement");
    if (!v.empty() && v[0] >= 0 && v[0] <= 3)
        params.cfa = static_cast<int>(v[0]);
    else
        note("colour filter arrangement");
    v = meta.get(ANDROID_SENSOR_DYNAMIC_BLACK_LEVEL, 4);
    if (v.empty()) v = meta.get(ANDROID_SENSOR_BLACK_LEVEL_PATTERN, 4);
    if (!v.empty())
        for (int i = 0; i < 4; ++i) params.black[i] = v[i];
    v = meta.get(ANDROID_SENSOR_DYNAMIC_WHITE_LEVEL);
    if (v.empty()) v = meta.get(ANDROID_SENSOR_INFO_WHITE_LEVEL);
    if (!v.empty() && v[0] > params.black[0] + 1) params.white = v[0];
    v = meta.get(ANDROID_COLOR_CORRECTION_GAINS, 4);
    if (!v.empty())
        for (int i = 0; i < 4; ++i) params.gains[i] = v[i];
    else
        note("colour gains");
    v = meta.get(ANDROID_COLOR_CORRECTION_TRANSFORM, 9);
    if (!v.empty())
        for (int i = 0; i < 9; ++i) params.ccm[i] = v[i];
    else
        note("colour transform");
    std::vector<float> map = meta.get(ANDROID_STATISTICS_LENS_SHADING_MAP, 8);
    if (!map.empty()) {
        int gw = 0, gh = 0;
        v = meta.get(ANDROID_LENS_INFO_SHADING_MAP_SIZE, 2);
        if (!v.empty()) gw = static_cast<int>(v[0]), gh = static_cast<int>(v[1]);
        size_t points = map.size() / 4;
        if (gw <= 1 || gh <= 1 || static_cast<size_t>(gw) * gh != points) {
            // No size: the factor pair with the frame's aspect ratio.
            gw = gh = 0;
            double best = 1e9, aspect = static_cast<double>(width) / height;
            for (size_t h = 2; h * h <= points * 4; ++h)
                if (points % h == 0 && points / h > 1) {
                    double d = std::abs(static_cast<double>(points / h) / h - aspect);
                    if (d < best) best = d, gw = static_cast<int>(points / h), gh = static_cast<int>(h);
                }
        }
        if (gw > 1 && gh > 1) {
            params.lscWidth = gw;
            params.lscHeight = gh;
            params.lsc.assign(map.begin(), map.begin() + static_cast<size_t>(gw) * gh * 4);
        } else {
            note("lens shading map size");
        }
    } else {
        note("lens shading map");
    }
    return params;
}

// RAW16 buffers that hold a balanced mosaic (the super resolution output, rawsr.h: black 0, shading
// and white balance applied, white kBalancedWhite), by the DMA-BUF inode of their first plane: the
// node that wrote it and the Raw2Yuv node that develops it may map the buffer at other addresses,
// the inode is the same. The development then skips black, shading and gains.
constexpr float kBalancedWhite = 16383.0f;
std::mutex gBalancedLock;
std::map<uint64_t, bool> gBalanced;

uint64_t inodeOf(const ImageParams& p) {
    const int fd = field<int>(p, 100);
    struct stat st;
    return fd >= 0 && fstat(fd, &st) == 0 ? static_cast<uint64_t>(st.st_ino) : 0;
}

void markBalanced(const ImageParams& p) {
    const uint64_t inode = inodeOf(p);
    if (inode == 0) return;
    std::lock_guard<std::mutex> guard(gBalancedLock);
    gBalanced[inode] = true;
}

// true once per marked buffer (the mark is taken).
bool takeBalanced(const ImageParams& p) {
    const uint64_t inode = inodeOf(p);
    if (inode == 0) return false;
    std::lock_guard<std::mutex> guard(gBalancedLock);
    return gBalanced.erase(inode) > 0;
}

// The GPU accelerator of the MFNR (mfnr_cl.cpp), one per process, created on first use, only with
// /data/vendor/camera/hyos_mfnr_gpu present; nullptr (the CPU) otherwise or when OpenCL is missing.
// The CPU is the default since 23/12/2026 (owner's decision): a 6-frame 4032x3024 burst merged in
// 0.5-0.8 s on the CPU against 2.7-2.9 s on the Mali-G77, which also warmed the phone more.
const char kMfnrGpuSwitch[] = "/data/vendor/camera/hyos_mfnr_gpu";

hyos::mfnr::Accelerator* mfnrAccelerator() {
    static std::once_flag once;
    static std::unique_ptr<hyos::mfnr::Accelerator> gpu;
    if (access(kMfnrGpuSwitch, F_OK) != 0) return nullptr;
    std::call_once(once, [] {
        const char* error = nullptr;
        gpu = hyos::mfnr::createOpenCl(&error);
        if (gpu)
            LOGI("mfnr: %s for the alignment and the merge", gpu->name());
        else
            LOGW("mfnr: no OpenCL (%s), merging on the CPU", error ? error : "?");
    });
    return gpu.get();
}

// The sub-pixel warp of the MFNR (step 3b of mfnr.cpp) on the Exynos GDC (src/hwgdc.h), on by default since
// 24/12/2026 (the owner found the photos sharper); /data/vendor/camera/hyos_mfnr_gdc_off turns it off (checked for
// every photo). Each warped frame goes into a cached
// ION buffer of the camera service (hyos_ion_alloc, service/dmabufheap_compat.cpp: the plugin runs in
// it), mapped for the merge and freed with the warper; the frames themselves are never written (the
// engine may hand the same buffer to other nodes). It needs every frame's DMA-BUF and the packed
// layout the GDC reads (row stride = width, chroma right after the luma); otherwise the merge goes on
// aligned to the whole pixel. The caches: a source the CPU may have written is cleaned before the
// hardware reads it, a destination is invalidated before the CPU reads it.
const char kMfnrGdcOffSwitch[] = "/data/vendor/camera/hyos_mfnr_gdc_off";

class GdcWarper final : public hyos::mfnr::Warper {
public:
    // The warp buffers are allocated on a thread from here: an 18 MB cached ION buffer takes ~35 ms, and the
    // merge's alignment, which runs meanwhile, takes longer.
    explicit GdcWarper(const std::vector<Frame>& frames) {
        for (const Frame& f : frames) fds_.push_back({f.image.y, f.fd});
        if (frames.size() < 2) return;
        const hyos::mfnr::Image& im = frames[0].image;
        const size_t bytes = static_cast<size_t>(im.width) * im.height * 3 / 2;
        const size_t count = frames.size() - 1;
        allocator_ = std::thread([this, bytes, count] {
            using Alloc = int (*)(size_t, int);
            static const Alloc alloc = reinterpret_cast<Alloc>(dlsym(RTLD_DEFAULT, "hyos_ion_alloc"));
            if (alloc == nullptr) return;
            for (size_t k = 0; k < count; ++k) {
                Buffer b;
                b.bytes = bytes;
                b.fd = alloc(bytes, 1);
                if (b.fd < 0) return;
                b.map = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, b.fd, 0);
                buffers_.push_back(b);
                if (b.map == MAP_FAILED) return;
            }
        });
    }
    ~GdcWarper() override {
        if (allocator_.joinable()) allocator_.join();
        for (Buffer& b : buffers_) {
            if (b.map != MAP_FAILED) {
                sync(b.fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ);
                munmap(b.map, b.bytes);
            }
            close(b.fd);
        }
    }
    const char* name() const override { return "GDC"; }

    bool warp(const std::vector<hyos::mfnr::Image>& frames, const std::vector<int>& which,
              const std::vector<hyos::mfnr::Field>& fields, std::vector<hyos::mfnr::Image>& warped) override {
        using Clock = std::chrono::steady_clock;
        auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
        const auto t0 = Clock::now();
        if (allocator_.joinable()) allocator_.join();
        const auto t1 = Clock::now();
        double syncMs = 0, gdcMs = 0;
        warped = frames;
        size_t next = 0;
        for (int i : which) {
            const hyos::mfnr::Image& im = frames[i];
            const int fd = fdOf(im.y);
            const uint32_t w = static_cast<uint32_t>(im.width), h = static_cast<uint32_t>(im.height);
            if (fd < 0 || im.stride != im.width || im.uv != im.y + static_cast<size_t>(w) * h || (w & 3) || (h & 1)) {
                LOGI("mfnr: frame %d not warpable on the GDC (fd %d, stride %d for width %u, chroma at %+td)", i, fd,
                     im.stride, w, im.uv - im.y);
                return false;
            }
            if (next >= buffers_.size() || buffers_[next].map == MAP_FAILED ||
                buffers_[next].bytes < static_cast<size_t>(w) * h * 3 / 2) {
                LOGW("mfnr: no warp buffer for frame %d (%zu allocated; hyos_ion_alloc %s)", i, buffers_.size(),
                     dlsym(RTLD_DEFAULT, "hyos_ion_alloc") ? "present" : "missing");
                return false;
            }
            const Buffer& b = buffers_[next++];
            hyos::gdc::Grid grid;
            for (int a = 0; a < hyos::gdc::kGridY; ++a)
                for (int c = 0; c < hyos::gdc::kGridX; ++c) {
                    grid.dx[a][c] = hyos::gdc::unitsX(fields[i].dx[a][c], w);
                    grid.dy[a][c] = hyos::gdc::unitsY(fields[i].dy[a][c], h);
                }
            auto s0 = Clock::now();
            sync(fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_RW);
            sync(fd, DMA_BUF_SYNC_END | DMA_BUF_SYNC_RW);
            // The same format on both sides: the GDC moves the chroma pairs as they are, whatever their order.
            const hyos::gdc::Format f = hyos::gdc::Format::kNv12;
            auto s1 = Clock::now();
            if (!hyos::gdc::warp({f, w, h, fd}, {f, w, h, b.fd}, grid)) return false;
            auto s2 = Clock::now();
            sync(b.fd, DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ);
            auto s3 = Clock::now();
            syncMs += ms(s0, s1) + ms(s2, s3);
            gdcMs += ms(s1, s2);
            uint8_t* p = static_cast<uint8_t*>(b.map);
            warped[i] = {p, p + static_cast<size_t>(w) * h, im.width, im.height, im.width, im.width};
        }
        LOGI("mfnr: GDC warp of %zu frames: %.0f ms waiting for the buffers, %.0f ms cache syncs, %.0f ms on the GDC",
             which.size(), ms(t0, t1), syncMs, gdcMs);
        return true;
    }

private:
    struct Buffer {
        int fd = -1;
        void* map = MAP_FAILED;
        size_t bytes = 0;
    };
    static void sync(int fd, uint64_t flags) {
        dma_buf_sync s{flags};
        ioctl(fd, DMA_BUF_IOCTL_SYNC, &s);
    }
    int fdOf(const uint8_t* y) const {
        for (const auto& e : fds_)
            if (e.first == y) return e.second;
        return -1;
    }
    std::vector<std::pair<const uint8_t*, int>> fds_;
    std::vector<Buffer> buffers_;
    std::thread allocator_;
};

std::unique_ptr<GdcWarper> mfnrWarper(const std::vector<Frame>& frames) {
    if (access(kMfnrGdcOffSwitch, F_OK) == 0 || frames.empty()) return nullptr;
    return std::make_unique<GdcWarper>(frames);
}

// One backend per process, shared by every Raw2Yuv node: the GPU, or the CPU when OpenCL is
// missing or fails.
std::mutex gBackendLock;
std::unique_ptr<hyos::raw2yuv::Raw2Yuv> gGpu, gCpu;
bool gGpuTried = false;

bool develop(const hyos::raw2yuv::RawImage& raw, const hyos::raw2yuv::Params& params,
             const hyos::raw2yuv::YuvImage& out, const char** used) {
    std::lock_guard<std::mutex> guard(gBackendLock);
    if (!gGpuTried) {
        gGpuTried = true;
        const char* error = nullptr;
        gGpu = hyos::raw2yuv::createOpenCl(&error);
        if (gGpu)
            LOGI("raw2yuv: %s", gGpu->name());
        else
            LOGW("raw2yuv: no OpenCL (%s), developing on the CPU", error ? error : "unknown");
    }
    if (gGpu) {
        if (gGpu->develop(raw, params, out)) {
            *used = gGpu->name();
            return true;
        }
        LOGW("raw2yuv: %s failed, developing on the CPU", gGpu->name());
    }
    if (!gCpu) gCpu = hyos::raw2yuv::createCpu(8);
    *used = gCpu->name();
    return gCpu->develop(raw, params, out);
}

void dumpRaw(const hyos::raw2yuv::RawImage& raw, long stamp, const char* tag = "raw", int index = -1) {
    mkdir(kDumpDir, 0770);
    char path[256];
    if (index < 0)
        snprintf(path, sizeof path, "%s/%ld_%s_%dx%d.raw16", kDumpDir, stamp, tag, raw.width, raw.height);
    else
        snprintf(path, sizeof path, "%s/%ld_%s%d_%dx%d.raw16", kDumpDir, stamp, tag, index, raw.width, raw.height);
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0660);
    if (fd < 0) {
        LOGW("dump %s: %s", path, strerror(errno));
        return;
    }
    bool ok = true;
    size_t row = static_cast<size_t>(raw.width) * 2;
    for (int y = 0; y < raw.height && ok; ++y)
        ok = write(fd, raw.data + static_cast<size_t>(y) * raw.stride, row) == static_cast<ssize_t>(row);
    close(fd);
    LOGI("dump %s%s", path, ok ? "" : " (short write)");
}

// ---- the plugin ---------------------------------------------------------------------------------

// Virtual slot order of rodin's PluginWraper (docs/micam-adapter.md); the defaults are the ones of
// rodin's memcpy plugin.
class HwprocPlugin {
public:
    virtual int initialize(void* createInfo, MiaNodeInterface nodeInterface);  // 2
    virtual int preProcess(void* preProcessInfo) { return 0; }                // 3
    virtual bool needPreProcess(void* miaParams) { return false; }            // 4
    virtual int processRequest(ProcessRequestInfo* info);                      // 5
    virtual int processRequestV2(void* info) { return 0; }                     // 6
    virtual void slot7(void*, void*, bool* out) { *out = false; }              // 7
    virtual void slot8(void*, void*, bool* out) { *out = false; }              // 8
    virtual void customizeOutBufferFormats(void*, const void*, const void*, const void*) {}  // 9
    virtual int postProcess() { return 0; }                                    // 10
    virtual int flushRequest(void* info);                                      // 11
    virtual void destroy();                                                    // 12
    virtual bool isEnabled(void* miaParams) { return true; }                   // 13
    virtual void reset() {}                                                    // 14
    virtual int slot15() { return -1; }                                        // 15
    virtual int slot16() { return -1; }                                        // 16
    virtual ~HwprocPlugin() = default;                                         // 17, 18
    virtual void imageParamsToBuffer(const ImageParams* in, MiImageBuffer* out);  // 19
    virtual bool isPreProcessed() { return false; }                            // 20
    virtual bool supportPreProcess() { return false; }                         // 21

private:
    int merge(std::vector<Frame>& frames, const ImageParams& outParams);
    int developRaw(const ImageParams& in, const ImageParams& outParams);
    int copyRaw(const ImageParams& in, const ImageParams& outParams);
    int rawBurst(const ImageParams& in, const ImageParams* outParams);
    int mergeRaw();

    MiaNodeInterface node_{};
    std::string instance_;
    std::mutex lock_;
    std::vector<Frame> pending_;  // frames of a burst delivered one per call
    uint64_t requests_ = 0;
    // A RAW16 burst into a RAW16 output (the super night node, RawSuperlightInstance): one frame per
    // call, the output buffer on the first call only, the frame count in xiaomi.multiframe.inputNum
    // (rodin's ArcSoft node works the same way: it merges on the last frame).
    struct RawFrame {
        std::vector<uint16_t> data;
        int width = 0, height = 0;
    };
    std::vector<RawFrame> rawPending_;
    ImageParams rawOut_{};
    bool rawHaveOut_ = false;
    int rawExpected_ = 0;
    float rawBlack_ = 0, rawWhite_ = 1023;
    // The burst's development parameters and crop (first frame): a super resolution burst
    // (xiaomi.superResolution.enabled) or a zoomed one goes through rawsr instead of rawmerge.
    hyos::raw2yuv::Params rawParams_;
    hyos::rawsr::Rect rawCrop_;
    bool rawSr_ = false;
    int superResolve();
};

int HwprocPlugin::initialize(void* createInfo, MiaNodeInterface nodeInterface) {
    node_ = nodeInterface;
    // CreateInfo: nodeInstance std::string @8.
    if (createInfo) instance_ = *reinterpret_cast<const std::string*>(static_cast<const char*>(createInfo) + 8);
    LOGI("initialize %s (%p)", instance_.c_str(), this);
    return 0;
}

int HwprocPlugin::flushRequest(void*) {
    std::lock_guard<std::mutex> guard(lock_);
    if (!pending_.empty()) LOGI("%s: flush drops %zu pending frames", instance_.c_str(), pending_.size());
    pending_.clear();
    // A RAW burst cut short (a frame lost): what arrived is merged, so the photo still completes.
    if (rawHaveOut_ && !rawPending_.empty()) {
        LOGW("%s: flush with %zu of %d RAW frames: merging them", instance_.c_str(), rawPending_.size(), rawExpected_);
        mergeRaw();
    }
    rawPending_.clear();
    rawHaveOut_ = false;
    return 0;
}

void HwprocPlugin::destroy() {
    std::lock_guard<std::mutex> guard(lock_);
    pending_.clear();
    rawPending_.clear();
    rawHaveOut_ = false;
    LOGI("destroy %s", instance_.c_str());
}

void HwprocPlugin::imageParamsToBuffer(const ImageParams* in, MiImageBuffer* out) {
    // As rodin's memcpy plugin (slot 19).
    out->format = field<uint32_t>(*in, 0);
    out->width = field<uint32_t>(*in, 4);
    out->height = field<uint32_t>(*in, 8);
    out->stride = field<uint32_t>(*in, 40);
    out->scanline = field<uint32_t>(*in, 44);
    out->numberOfPlanes = field<uint32_t>(*in, 96);
    for (uint32_t i = 0; i < out->numberOfPlanes && i < 3; ++i) {
        out->plane[i] = field<uint8_t*>(*in, 112 + 8 * i);
        out->fd[i] = field<int>(*in, 100 + 4 * i);
    }
    out->field76 = field<uint32_t>(*in, 24);
}

int HwprocPlugin::merge(std::vector<Frame>& frames, const ImageParams& outParams) {
    hyos::mfnr::Image out;
    if (!toImage(outParams, &out)) {
        LOGE("%s: output buffer without an address", instance_.c_str());
        return -1;
    }
    bool dump = access(kDumpTrigger, F_OK) == 0;
    long stamp = static_cast<long>(time(nullptr));
    std::vector<hyos::mfnr::Image> images;
    for (size_t i = 0; i < frames.size(); ++i) {
        images.push_back(frames[i].image);
        if (dump) dumpImage(frames[i].image, "in", static_cast<int>(i), stamp);
    }
    uint32_t inFormat = frames[0].format, outFormat = field<uint32_t>(outParams, 0);
    if (inFormat != outFormat)
        LOGI("%s: input format %#x, output %#x", instance_.c_str(), inFormat, outFormat);
    bool sameSize = true;
    for (auto& im : images) sameSize = sameSize && im.width == out.width && im.height == out.height;
    if (!sameSize) {
        LOGW("%s: input %dx%d, output %dx%d: copying the first frame", instance_.c_str(), images[0].width,
             images[0].height, out.width, out.height);
        copyImage(images[0], out);
        return 0;
    }
    hyos::mfnr::Stats st;
    std::unique_ptr<GdcWarper> warper = mfnrWarper(frames);
    if (!hyos::mfnr::merge(images, out, &st, 8, mfnrAccelerator(), warper.get())) {
        LOGW("%s: merge refused (%zu frames %dx%d): copying the first frame", instance_.c_str(), images.size(),
             out.width, out.height);
        copyImage(images[0], out);
        toneHdr(out, frames[0].hdrGain, instance_.c_str());
        return 0;
    }
    char line[512];
    int len = snprintf(line, sizeof line,
                       "%s: %d frames merged in %.0f ms (alignment on the %s, merge on the %s), reference %d, %d left "
                       "out for their exposure; level/sharpness/offset/weight:",
                       instance_.c_str(), st.frames, st.milliseconds, st.acceleratedAlign ? "GPU" : "CPU",
                       st.acceleratedMerge ? "GPU" : "CPU", st.reference, st.leftOut);
    for (int i = 0; i < st.frames && len < static_cast<int>(sizeof line) - 48; ++i)
        len += snprintf(line + len, sizeof line - len, " [%.0f %.1f %+d,%+d %.2f]", st.level[i], st.sharpness[i],
                        st.globalDx[i], st.globalDy[i], st.meanWeight[i]);
    LOGI("%s", line);
    LOGI("%s: noise per bin %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f", instance_.c_str(), st.noise[0], st.noise[1],
         st.noise[2], st.noise[3], st.noise[4], st.noise[5], st.noise[6], st.noise[7]);
    if (warper)
        LOGI("%s: sub-pixel warp on the GDC %s in %.0f ms (mean tile fraction %.2f px)", instance_.c_str(),
             st.warped ? "done" : "refused, aligned to the whole pixel", st.warpMilliseconds, st.subpixel);
    // A YUV HDR photo: the burst lacks the light its reference frame carries in its metadata.
    if (st.reference >= 0 && st.reference < static_cast<int>(frames.size()))
        toneHdr(out, frames[st.reference].hdrGain, instance_.c_str());
    if (dump) dumpImage(out, "out", 0, stamp);
    return 0;
}

// Brightness of the development. The Samsung ISP brightens its own YUV after the RAW (digital gain
// and its tone curve); a RAW developed with the plain sRGB curve came out at luma 35/255 from a
// night burst (RAW means 12-18 DN of 1023, 09/12/2026). The tone curve becomes
// sRGB(g x / (1 + (g - 1) x)): slope g in the shadows, a soft shoulder that still ends at 1 (no
// clipping added), with g chosen so the mean linear green lands on kTarget. Measured on every 8th
// row and column of the green sites, after black and white level; g stays within 1..kMaxGain.
constexpr float kTarget = 0.15f;
constexpr float kMaxGain = 16.0f;

float autoGain(const hyos::raw2yuv::RawImage& raw, const hyos::raw2yuv::Params& p, double* mean) {
    double sum = 0;
    uint64_t n = 0;
    for (int y = 0; y < raw.height; y += 8)
        for (int x = 0; x < raw.width; x += 8) {
            int gx = x + (hyos::raw2yuv::channelOf(p.cfa, x, y) == 1 || hyos::raw2yuv::channelOf(p.cfa, x, y) == 2 ? 0 : 1);
            int c = hyos::raw2yuv::channelOf(p.cfa, gx, y);
            float range = p.white - p.black[c];
            if (range <= 1) continue;
            float v = (raw.data[static_cast<size_t>(y) * raw.stride + gx] - p.black[c]) / range;
            sum += std::clamp(v, 0.0f, 1.0f);
            ++n;
        }
    double m = n ? sum / n : 0;
    *mean = m;
    if (m <= 1e-4) return kMaxGain;
    if (m >= kTarget) return 1.0f;
    double g = kTarget * (1 - m) / (m * (1 - kTarget));
    return static_cast<float>(std::clamp(g, 1.0, static_cast<double>(kMaxGain)));
}

std::vector<float> gainCurve(float g, int points) {
    std::vector<float> srgb = hyos::raw2yuv::srgbCurve(points);
    std::vector<float> curve(points);
    for (int i = 0; i < points; ++i) {
        float x = static_cast<float>(i) / (points - 1);
        float y = g * x / (1 + (g - 1) * x);
        float t = y * (points - 1);
        int k = std::min(static_cast<int>(t), points - 2);
        float f = t - k;
        curve[i] = srgb[k] * (1 - f) + srgb[k + 1] * f;
    }
    return curve;
}

int HwprocPlugin::developRaw(const ImageParams& in, const ImageParams& outParams) {
    hyos::raw2yuv::RawImage raw;
    hyos::mfnr::Image out;
    if (!toRaw(in, &raw) || !toImage(outParams, &out)) {
        LOGE("%s: RAW input or YUV output without an address", instance_.c_str());
        return -1;
    }
    std::string missing;
    hyos::raw2yuv::Params params = frameParams(in, raw.width, raw.height, &missing);
    if (takeBalanced(in)) {
        // Our super resolution output: black, shading and white balance are already in it.
        for (int c = 0; c < 4; ++c) params.black[c] = 0, params.gains[c] = 1;
        params.white = kBalancedWhite;
        params.lsc.clear();
        params.lscWidth = params.lscHeight = 0;
        LOGI("%s: balanced RAW (super resolution): black, shading and gains skipped", instance_.c_str());
    } else if (!missing.empty()) {
        LOGW("%s: no %s in the frame metadata, default used", instance_.c_str(), missing.c_str());
    }
    // Local tone map first (lifts the areas far below the bright end; nothing on a scene of low
    // range), then the global gain from the mean as the local map leaves it.
    hyos::raw2yuv::LocalToneStats local;
    bool mapped = hyos::raw2yuv::localToneMap(raw, &params, hyos::raw2yuv::LocalTone(), &local);
    double greenMean = 0;
    float gain = autoGain(raw, params, &greenMean);
    if (mapped && local.meanBefore > 1e-6) {
        double m = greenMean * local.meanAfter / local.meanBefore;
        gain = m >= kTarget ? 1.0f
                            : static_cast<float>(std::clamp(kTarget * (1 - m) / (std::max(m, 1e-4) * (1 - kTarget)), 1.0,
                                                            static_cast<double>(kMaxGain)));
    }
    if (gain > 1.01f) params.tone = gainCurve(gain, 4096);
    LOGI("%s: mean linear green %.4f, scene range %.1f stops, local gain up to %.1f (mean %.4f -> %.4f), "
         "development gain %.2f",
         instance_.c_str(), greenMean, local.rangeStops, local.maxGain, local.meanBefore, local.meanAfter, gain);
    // NV12: the capture plugins read YCbCr_420_888 as NV12 (the adapter swaps the Samsung photo
    // frames to it, session.cpp swapChroma), and this node feeds the same chain.
    hyos::raw2yuv::YuvImage yuv{out.y, out.uv, out.width & ~1, out.height & ~1, out.stride, out.uvStride, false};
    std::vector<uint8_t> scratch;
    bool sameSize = yuv.width == raw.width && yuv.height == raw.height;
    if (!sameSize) {
        // Developed at the RAW size, then the centre copied (no scaler in this node).
        LOGW("%s: RAW %dx%d, output %dx%d: centre copy", instance_.c_str(), raw.width, raw.height, yuv.width,
             yuv.height);
        size_t luma = static_cast<size_t>(raw.width) * raw.height;
        scratch.resize(luma + luma / 2);
        yuv = {scratch.data(), scratch.data() + luma, raw.width, raw.height, raw.width, raw.width, false};
    }
    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    const char* used = "?";
    bool ok = develop(raw, params, yuv, &used);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    if (!ok) {
        LOGE("%s: development failed (%s)", instance_.c_str(), used);
        return -1;
    }
    if (!sameSize) {
        int w = std::min(raw.width, out.width) & ~1, h = std::min(raw.height, out.height) & ~1;
        int x0 = ((raw.width - w) / 2) & ~1, y0 = ((raw.height - h) / 2) & ~1;
        for (int y = 0; y < h; ++y)
            std::memcpy(out.y + static_cast<size_t>(y) * out.stride, yuv.y + static_cast<size_t>(y + y0) * yuv.yStride + x0, w);
        for (int y = 0; y < h / 2; ++y)
            std::memcpy(out.uv + static_cast<size_t>(y) * out.uvStride,
                        yuv.uv + static_cast<size_t>(y + y0 / 2) * yuv.uvStride + x0, w);
    }
    LOGI("%s: RAW %dx%d developed on %s in %.0f ms (cfa %d, white %.0f, gains %.3f %.3f %.3f %.3f, shading %dx%d)",
         instance_.c_str(), raw.width, raw.height, used, ms, params.cfa, params.white, params.gains[0], params.gains[1],
         params.gains[2], params.gains[3], params.lscWidth, params.lscHeight);
    if (access(kDumpTrigger, F_OK) == 0) {
        long stamp = static_cast<long>(time(nullptr));
        dumpRaw(raw, stamp);
        dumpImage(out, "developed", 0, stamp);
    }
    return 0;
}

int HwprocPlugin::copyRaw(const ImageParams& in, const ImageParams& outParams) {
    hyos::raw2yuv::RawImage from, to;
    uint16_t* target = nullptr;
    if (!toRaw(in, &from) || !toRaw(outParams, &to, &target)) {
        LOGE("%s: RAW input or output without an address", instance_.c_str());
        return -1;
    }
    if (from.data == to.data) return 0;
    int w = std::min(from.width, to.width), h = std::min(from.height, to.height);
    if (w != from.width || h != from.height)
        LOGW("%s: RAW %dx%d into %dx%d", instance_.c_str(), from.width, from.height, to.width, to.height);
    for (int y = 0; y < h; ++y)
        std::memcpy(target + static_cast<size_t>(y) * to.stride, from.data + static_cast<size_t>(y) * from.stride,
                    static_cast<size_t>(w) * 2);
    LOGI("%s: RAW %dx%d passed through", instance_.c_str(), w, h);
    return 0;
}

// The frame count of the burst a frame belongs to (the core's xiaomi.multiframe.inputNum), 0 when
// the frame does not carry it.
int burstCount(const ImageParams& p) {
    std::vector<float> v = FrameMetadata(p).get("xiaomi.multiframe.inputNum");
    return v.empty() ? 0 : static_cast<int>(v[0]);
}

// The crop of a frame (android.scaler.cropRegion of its result, in active array coordinates) in the
// RAW's pixels: scaled by the RAW size over the active array (android.sensor.info.activeArraySize
// when the engine attached it, else the RAW size itself). Empty: no crop region.
hyos::rawsr::Rect burstCrop(const ImageParams& p, int width, int height) {
    FrameMetadata meta(p);
    std::vector<float> c = meta.get(ANDROID_SCALER_CROP_REGION, 4);
    if (c.empty() || c[2] <= 0 || c[3] <= 0) return {};
    float aw = static_cast<float>(width), ah = static_cast<float>(height), ax = 0, ay = 0;
    std::vector<float> a = meta.get(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, 4);
    if (!a.empty() && a[2] > 0 && a[3] > 0) ax = a[0], ay = a[1], aw = a[2], ah = a[3];
    const float sx = width / aw, sy = height / ah;
    hyos::rawsr::Rect r;
    r.x = static_cast<int>(std::lround((c[0] - ax) * sx));
    r.y = static_cast<int>(std::lround((c[1] - ay) * sy));
    r.width = static_cast<int>(std::lround(c[2] * sx));
    r.height = static_cast<int>(std::lround(c[3] * sy));
    return r;
}

int HwprocPlugin::rawBurst(const ImageParams& in, const ImageParams* outParams) {
    hyos::raw2yuv::RawImage raw;
    if (!toRaw(in, &raw)) {
        LOGE("%s: RAW burst frame without an address", instance_.c_str());
        return -1;
    }
    if (outParams) {
        if (rawHaveOut_ && !rawPending_.empty()) {
            // A new burst before the last one completed: finish that one with what it got.
            LOGW("%s: new RAW burst with %zu of %d frames pending: merging them", instance_.c_str(),
                 rawPending_.size(), rawExpected_);
            mergeRaw();
        }
        rawOut_ = *outParams;
        rawHaveOut_ = true;
        rawPending_.clear();
        rawExpected_ = std::clamp(burstCount(in), 1, hyos::rawmerge::kMaxFrames);
        std::string missing;
        hyos::raw2yuv::Params params = frameParams(in, raw.width, raw.height, &missing);
        rawBlack_ = (params.black[0] + params.black[1] + params.black[2] + params.black[3]) / 4;
        rawWhite_ = params.white;
        rawParams_ = params;
        rawCrop_ = burstCrop(in, raw.width, raw.height);
        std::vector<float> sr = FrameMetadata(in).get("xiaomi.superResolution.enabled");
        rawSr_ = !sr.empty() && sr[0] != 0;
        const bool zoomed = rawCrop_.width > 0 && rawCrop_.width < raw.width * 0.97f;
        LOGI("%s: RAW burst of %d frames (%s), black %.0f white %.0f, crop %d,%d %dx%d%s%s", instance_.c_str(),
             rawExpected_, burstCount(in) > hyos::rawmerge::kMaxFrames ? "capped" : "xiaomi.multiframe.inputNum",
             rawBlack_, rawWhite_, rawCrop_.x, rawCrop_.y, rawCrop_.width, rawCrop_.height,
             rawSr_ ? ", super resolution" : "", zoomed && !rawSr_ ? ", zoomed" : "");
        rawSr_ = rawSr_ || zoomed;
    }
    if (static_cast<int>(rawPending_.size()) < rawExpected_) {
        RawFrame f;
        f.width = raw.width;
        f.height = raw.height;
        f.data.resize(static_cast<size_t>(raw.width) * raw.height);
        for (int y = 0; y < raw.height; ++y)
            std::memcpy(f.data.data() + static_cast<size_t>(y) * raw.width, raw.data + static_cast<size_t>(y) * raw.stride,
                        static_cast<size_t>(raw.width) * 2);
        rawPending_.push_back(std::move(f));
    }
    LOGI("%s: RAW frame %zu of %d kept", instance_.c_str(), rawPending_.size(), rawExpected_);
    if (static_cast<int>(rawPending_.size()) < rawExpected_) return 0;
    int result = mergeRaw();
    rawPending_.clear();
    rawHaveOut_ = false;
    return result;
}

// The super resolution of the burst into the RAW16 output (rawsr.h): the crop, fitted to the
// output's aspect ratio around its centre, at the output size, balanced (markBalanced). 1 when it
// was refused (the caller merges instead).
int HwprocPlugin::superResolve() {
    hyos::raw2yuv::RawImage out;
    uint16_t* target = nullptr;
    if (!toRaw(rawOut_, &out, &target)) return 1;
    hyos::rawsr::Rect crop = rawCrop_;
    if (crop.width > 0 && crop.height > 0) {
        const double want = static_cast<double>(out.width) / out.height, have = static_cast<double>(crop.width) / crop.height;
        if (have > want * 1.01) {
            const int w = static_cast<int>(std::lround(crop.height * want));
            crop.x += (crop.width - w) / 2;
            crop.width = w;
        } else if (have < want / 1.01) {
            const int h = static_cast<int>(std::lround(crop.width / want));
            crop.y += (crop.height - h) / 2;
            crop.height = h;
        }
    }
    std::vector<hyos::rawsr::Raw> frames;
    for (auto& f : rawPending_) frames.push_back({f.data.data(), f.width, f.height, f.width});
    hyos::rawsr::Balance b;
    b.cfa = rawParams_.cfa;
    for (int c = 0; c < 4; ++c) b.black[c] = rawParams_.black[c], b.gains[c] = rawParams_.gains[c];
    b.white = rawParams_.white;
    if (!rawParams_.lsc.empty()) {
        b.lscWidth = rawParams_.lscWidth;
        b.lscHeight = rawParams_.lscHeight;
        b.lsc = rawParams_.lsc.data();
    }
    hyos::rawsr::Stats st;
    if (!hyos::rawsr::superResolve(frames, b, crop, {target, out.width, out.height, out.stride, kBalancedWhite}, &st, 8)) {
        LOGW("%s: super resolution refused (%zu frames %dx%d into %dx%d)", instance_.c_str(), rawPending_.size(),
             rawPending_[0].width, rawPending_[0].height, out.width, out.height);
        return 1;
    }
    markBalanced(rawOut_);
    LOGI("%s: super resolution of %d of %d RAW frames, crop %d,%d %dx%d (zoom %.2f) in %.0f ms (align %.0f, merge %.0f), "
         "reference %d, %d sub-pixel phases, guide noise %.2f",
         instance_.c_str(), st.used, st.frames, crop.x, crop.y, crop.width, crop.height, st.zoom, st.milliseconds,
         st.alignMilliseconds, st.mergeMilliseconds, st.reference, st.phases, st.noise);
    char line[640];
    int len = snprintf(line, sizeof line, "%s: shift/off tiles/weight/sharpness:", instance_.c_str());
    for (int i = 0; i < st.frames && len < static_cast<int>(sizeof line) - 48; ++i)
        len += snprintf(line + len, sizeof line - len, " [%+.2f,%+.2f %.2f %.2f %.1f]", st.shiftX[i], st.shiftY[i],
                        st.offTiles[i], st.meanWeight[i], st.sharpness[i]);
    LOGI("%s", line);
    if (access(kDumpTrigger, F_OK) == 0) dumpRaw(out, static_cast<long>(time(nullptr)), "rawsr");
    return 0;
}

int HwprocPlugin::mergeRaw() {
    hyos::raw2yuv::RawImage out;
    uint16_t* target = nullptr;
    if (!rawHaveOut_ || rawPending_.empty() || !toRaw(rawOut_, &out, &target)) {
        LOGE("%s: RAW burst without an output buffer", instance_.c_str());
        return -1;
    }
    if (rawSr_) {
        bool dump = access(kDumpTrigger, F_OK) == 0;
        long stamp = static_cast<long>(time(nullptr));
        if (dump)
            for (size_t i = 0; i < rawPending_.size(); ++i)
                dumpRaw({rawPending_[i].data.data(), rawPending_[i].width, rawPending_[i].height, rawPending_[i].width},
                        stamp, "rawin", static_cast<int>(i));
        if (superResolve() == 0) return 0;
    }
    std::vector<hyos::rawmerge::Raw> frames;
    for (auto& f : rawPending_) frames.push_back({f.data.data(), f.width, f.height, f.width});
    bool dump = access(kDumpTrigger, F_OK) == 0;
    long stamp = static_cast<long>(time(nullptr));
    if (dump)
        for (size_t i = 0; i < rawPending_.size(); ++i)
            dumpRaw({rawPending_[i].data.data(), rawPending_[i].width, rawPending_[i].height, rawPending_[i].width}, stamp,
                    "rawin", static_cast<int>(i));
    hyos::rawmerge::Stats st;
    bool sameSize = rawPending_[0].width == out.width && rawPending_[0].height == out.height;
    if (!sameSize || !hyos::rawmerge::merge(frames, target, out.stride, rawBlack_, rawWhite_, &st, 8)) {
        LOGW("%s: RAW %dx%d into %dx%d, merge %s: copying the first frame", instance_.c_str(), rawPending_[0].width,
             rawPending_[0].height, out.width, out.height, sameSize ? "refused" : "skipped");
        int w = std::min(rawPending_[0].width, out.width), h = std::min(rawPending_[0].height, out.height);
        for (int y = 0; y < h; ++y)
            std::memcpy(target + static_cast<size_t>(y) * out.stride,
                        rawPending_[0].data.data() + static_cast<size_t>(y) * rawPending_[0].width, static_cast<size_t>(w) * 2);
        return 0;
    }
    char line[512];
    int len = snprintf(line, sizeof line,
                       "%s: %d RAW frames merged in %.0f ms (%d left out for their exposure), reference %d; "
                       "level/sharpness/offset/weight:",
                       instance_.c_str(), st.frames - st.dropped, st.milliseconds, st.dropped, st.reference);
    for (int i = 0; i < st.frames && len < static_cast<int>(sizeof line) - 48; ++i)
        len += snprintf(line + len, sizeof line - len, " [%.2f %.1f %+d,%+d %.2f]", st.brightness[i], st.sharpness[i],
                        st.globalDx[i], st.globalDy[i], st.meanWeight[i]);
    LOGI("%s", line);
    LOGI("%s: RAW noise per bin %.1f %.1f %.1f %.1f %.1f %.1f %.1f %.1f", instance_.c_str(), st.noise[0], st.noise[1],
         st.noise[2], st.noise[3], st.noise[4], st.noise[5], st.noise[6], st.noise[7]);
    if (dump) dumpRaw(out, stamp, "rawmerged");
    return 0;
}

int HwprocPlugin::processRequest(ProcessRequestInfo* info) {
    std::lock_guard<std::mutex> guard(lock_);
    ++requests_;
    size_t inCount = 0, outCount = 0;
    for (auto& [port, v] : info->inputBuffersMap) inCount += v.size();
    for (auto& [port, v] : info->outputBuffersMap) outCount += v.size();
    LOGI("%s: request %" PRIu64 ": %zu input image(s) on %zu port(s), %zu output(s), %zu pending", instance_.c_str(),
         requests_, inCount, info->inputBuffersMap.size(), outCount, pending_.size());
    for (auto& [port, v] : info->inputBuffersMap)
        for (size_t i = 0; i < v.size(); ++i) describe("in", port, i, v[i]);
    for (auto& [port, v] : info->outputBuffersMap)
        for (size_t i = 0; i < v.size(); ++i) describe("out", port, i, v[i]);

    // The inputs of this call, multi-frame port first (rodin's MFNR reads port 3).
    std::vector<const ImageParams*> inputs;
    auto multi = info->inputBuffersMap.find(3);
    if (multi != info->inputBuffersMap.end())
        for (auto& p : multi->second) inputs.push_back(&p);
    for (auto& [port, v] : info->inputBuffersMap)
        if (port != 3)
            for (auto& p : v) inputs.push_back(&p);

    const ImageParams* outParams = nullptr;
    for (auto& [port, v] : info->outputBuffersMap)
        if (!v.empty()) {
            outParams = &v[0];
            break;
        }

    // RAW16 in: a burst into RAW16 (one frame per call, xiaomi.multiframe.inputNum above 1) is
    // merged (rawmerge.h); otherwise developed (YUV out) or passed through (RAW16 out).
    if (!inputs.empty() && field<uint32_t>(*inputs[0], 0) == kFormatRaw16) {
        bool rawOut = outParams && field<uint32_t>(*outParams, 0) == kFormatRaw16;
        if (rawHaveOut_ || (rawOut && burstCount(*inputs[0]) > 1)) {
            if (inputs.size() > 1) LOGW("%s: %zu RAW inputs in one call, the first one used", instance_.c_str(), inputs.size());
            return rawBurst(*inputs[0], rawOut ? outParams : nullptr);
        }
        if (!outParams) {
            LOGW("%s: RAW input without an output", instance_.c_str());
            return 0;
        }
        if (inputs.size() > 1) LOGW("%s: %zu RAW inputs, the first one used", instance_.c_str(), inputs.size());
        return field<uint32_t>(*outParams, 0) == kFormatRaw16 ? copyRaw(*inputs[0], *outParams)
                                                               : developRaw(*inputs[0], *outParams);
    }

    std::vector<Frame> frames;
    for (const ImageParams* p : inputs) {
        Frame f;
        if (!toImage(*p, &f.image)) continue;
        f.format = field<uint32_t>(*p, 0);
        f.fd = field<int>(*p, 100);
        f.hdrGain = hdrGainOf(*p);
        frames.push_back(std::move(f));
    }
    if (frames.empty()) {
        LOGW("%s: no usable input", instance_.c_str());
        return outParams ? -1 : 0;
    }
    if (!outParams) {
        // A burst delivered one frame per call: keep a copy until the call with the output.
        for (size_t i = 0; i < inputs.size() && i < frames.size(); ++i) {
            if (pending_.size() >= static_cast<size_t>(hyos::mfnr::kMaxFrames)) break;
            pending_.push_back(copyFrame(*inputs[i], frames[i].image));
            pending_.back().hdrGain = frames[i].hdrGain;
        }
        LOGI("%s: kept, %zu pending", instance_.c_str(), pending_.size());
        return 0;
    }
    std::vector<Frame> all;
    for (auto& f : pending_) all.push_back(std::move(f));
    pending_.clear();
    for (auto& f : frames) all.push_back(std::move(f));
    if (all.size() > static_cast<size_t>(hyos::mfnr::kMaxFrames)) all.resize(hyos::mfnr::kMaxFrames);
    return merge(all, *outParams);
}

class HwprocProvider {
public:
    virtual ~HwprocProvider() = default;                                          // 2, 3
    virtual unsigned int getVersion() { return PluginWraperProvider::PLUMA_INTERFACE_VERSION; }  // 4
    virtual std::string getType() { return PluginWraperProvider::PLUMA_PROVIDER_TYPE; }          // 5
    virtual void* create() { return new HwprocPlugin(); }                         // 6
    virtual std::string getName() { return "com.xiaomi.plugin.hwproc"; }          // 7
};

}  // namespace

extern "C" __attribute__((visibility("default"))) int miviconnect(mialgo2::ProviderManager* manager) {
    auto* provider = new HwprocProvider();
    manager->add(reinterpret_cast<mialgo2::Provider*>(provider));
    LOGI("HyOS990 hwproc plugin registered (CPU MFNR, RAW16 development)");
    return 1;
}
