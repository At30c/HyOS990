// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: com.xiaomi.plugin.capbokeh for the Exynos MIVI stack, the CapbokehInstance node of the
// rear portrait photo graph (scripts/micam_stack.sh, dualbokehsnapshot.json). nezha's own plugin
// is built for the Qualcomm engine, whose plugin vtable and ImageParams differ from rodin's
// (docs/micam-portrait.md), so this one has rodin's ABI (rodin_plugin.h) and calls nezha's
// render library, libmiphone_capture_bokeh.so (CPU only), through its C API (nezha_bokeh.h),
// opened at run time.
//
// Ports: input 0 the master photo (YCbCr_420_888, NV12 planes), input 1 the depth packet of the
// CapdepthInstance node (Y16); output 0 the portrait photo, output 1 the photo without blur.
// Without a depth packet (an empty one: valid length 0), or when the library fails, output 0
// gets the photo unchanged, so the shot still completes.
//
// Blur level: nezha's default (11) until the aperture mapping is known; the property
// persist.vendor.camera.hyos.bokeh.level overrides it. Focus point: the centre of the frame.
// By At30c, GPL-3.0-or-later.
#include <android/log.h>
#include <dlfcn.h>
#include <sys/system_properties.h>

#include <algorithm>
#include <cinttypes>
#include <cstdlib>
#include <ctime>
#include <mutex>
#include <vector>

#include "nezha_bokeh.h"
#include "rodin_plugin.h"

#define LOG_TAG "HyosCapbokeh"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

using hyos::rodin::field;
using hyos::rodin::ImageParams;
namespace nz = hyos::nezha;

constexpr uint32_t kHalNv21 = 0x11, kHalYuv420 = 0x23, kHalRaw16 = 0x20;
constexpr uint32_t kHalY8 = 0x20203859, kHalY16 = 0x20363159;
constexpr int kDefaultBlurLevel = 11;
constexpr const char kLibrary[] = "libmiphone_capture_bokeh.so";
constexpr const char kPreParams[] = "/odm/etc/camera/dualcam_prebokeh_params_pro.json";
constexpr const char kParamsDir[] = "odm/etc/camera";
constexpr const char kParams[] = "/odm/etc/camera/dualcam_bokeh_params_pro.json";

// The library's entry points, resolved once per process.
struct Library {
    nz::BokehPreLaunchFn preLaunch = nullptr;
    nz::BokehLaunchFn launch = nullptr;
    nz::BokehProcessFn process = nullptr;
    nz::BokehDestroyFn preDestroy = nullptr;
    nz::BokehDestroyFn destroy = nullptr;
    bool ok = false;
};

const Library& library() {
    static Library lib;
    static std::once_flag once;
    std::call_once(once, [] {
        void* h = dlopen(kLibrary, RTLD_NOW | RTLD_LOCAL);
        if (!h) {
            LOGE("dlopen %s: %s", kLibrary, dlerror());
            return;
        }
        lib.preLaunch = reinterpret_cast<nz::BokehPreLaunchFn>(dlsym(h, "MialgoCaptureBokehPreLaunch"));
        lib.launch = reinterpret_cast<nz::BokehLaunchFn>(dlsym(h, "MialgoCaptureBokehLaunch"));
        lib.process = reinterpret_cast<nz::BokehProcessFn>(dlsym(h, "MialgoCaptureBokehProcess"));
        lib.preDestroy = reinterpret_cast<nz::BokehDestroyFn>(dlsym(h, "MialgoCaptureBokehPreDestory"));
        lib.destroy = reinterpret_cast<nz::BokehDestroyFn>(dlsym(h, "MialgoCaptureBokehDestory"));
        lib.ok = lib.preLaunch && lib.launch && lib.process && lib.preDestroy && lib.destroy;
        if (!lib.ok) LOGE("%s: an entry point is missing", kLibrary);
    });
    return lib;
}

int propertyInt(const char* name, int fallback) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0) return fallback;
    char* end = nullptr;
    long v = strtol(value, &end, 10);
    return end != value ? static_cast<int>(v) : fallback;
}

uint32_t miFormat(uint32_t hal) {
    switch (hal) {
        case kHalYuv420: return nz::kMiFormatYuv420;
        case kHalNv21: return nz::kMiFormatNv21;
        case kHalY8:
        case kHalY16: return nz::kMiFormatGray;
        case kHalRaw16: return nz::kMiFormatRaw16;
        default: return 0;
    }
}

// An engine image as the library's MiImage (the engine gives one stride and one scanline; the
// chroma plane of a 4:2:0 frame follows the luma when the engine gives no second address).
bool toMiImage(const ImageParams& p, nz::MiImage* out) {
    *out = {};
    out->format = miFormat(field<uint32_t>(p, 0));
    out->width = field<uint32_t>(p, 4);
    out->height = field<uint32_t>(p, 8);
    uint32_t stride = std::max(field<uint32_t>(p, 40), out->width);
    uint32_t scanline = std::max(field<uint32_t>(p, 44), out->height);
    uint32_t planes = std::clamp(field<uint32_t>(p, 96), 1u, 3u);
    if (!out->format || !out->width || !out->height || !field<uint8_t*>(p, 112)) return false;
    bool yuv = out->format == nz::kMiFormatYuv420 || out->format == nz::kMiFormatNv21;
    out->planeCount = yuv ? 2 : 1;
    for (uint32_t i = 0; i < out->planeCount; ++i) {
        out->stride[i] = stride;
        out->scanline[i] = i == 0 ? scanline : scanline / 2;
        out->plane[i] = i < planes ? field<uint8_t*>(p, 112 + 8 * i) : nullptr;
        out->fd[i] = i < planes ? field<int>(p, 100 + 4 * i) : -1;
    }
    if (yuv && !out->plane[1]) out->plane[1] = out->plane[0] + static_cast<size_t>(stride) * scanline;
    return true;
}

// A 4:2:0 frame copied plane by plane (the smaller of the two sizes).
void copyYuv(const nz::MiImage& from, const nz::MiImage& to) {
    uint32_t w = std::min(from.width, to.width), h = std::min(from.height, to.height);
    for (uint32_t y = 0; y < h; ++y)
        std::memcpy(to.plane[0] + static_cast<size_t>(y) * to.stride[0], from.plane[0] + static_cast<size_t>(y) * from.stride[0], w);
    for (uint32_t y = 0; y < h / 2; ++y)
        std::memcpy(to.plane[1] + static_cast<size_t>(y) * to.stride[1], from.plane[1] + static_cast<size_t>(y) * from.stride[1], w);
}

// NV21 to NV12 in place. The adapter leaves the portrait ZSL frames as the Samsung HAL fills them
// (NV21), while the engine and rodin's JPEG encoder read YCbCr_420_888 as NV12.
void swapChroma(const nz::MiImage& img) {
    for (uint32_t y = 0; y < img.height / 2; ++y) {
        uint8_t* row = img.plane[1] + static_cast<size_t>(y) * img.stride[1];
        for (uint32_t x = 0; x + 1 < img.width; x += 2) std::swap(row[x], row[x + 1]);
    }
}

int32_t readInt(const uint8_t* p, int offset) {
    int32_t v;
    std::memcpy(&v, p + offset, sizeof v);
    return v;
}
void writeInt(uint8_t* p, int offset, int32_t v) { std::memcpy(p + offset, &v, sizeof v); }

class CapbokehPlugin : public hyos::rodin::Plugin {
public:
    int initialize(void* createInfo, hyos::rodin::MiaNodeInterface nodeInterface) override;
    int processRequest(hyos::rodin::ProcessRequestInfo* info) override;
    int flushRequest(void*) override { return 0; }
    void destroy() override;
    ~CapbokehPlugin() override { destroy(); }

private:
    bool ensureLaunched(const nz::MiImage& main);
    int render(const nz::MiImage& main, const ImageParams& depthParams, const nz::MiImage& out);

    std::mutex lock_;
    void* handle_ = nullptr;
    bool preLaunched_ = false;
    uint32_t launchedWidth_ = 0, launchedHeight_ = 0;
    std::vector<uint8_t> depth_;  // a writable copy of the depth packet (the library appends to it)
    uint64_t requests_ = 0;
};

int CapbokehPlugin::initialize(void* createInfo, hyos::rodin::MiaNodeInterface nodeInterface) {
    Plugin::initialize(createInfo, nodeInterface);
    LOGI("initialize %s (%p)", instance_.c_str(), this);
    return 0;
}

void CapbokehPlugin::destroy() {
    std::lock_guard<std::mutex> guard(lock_);
    const Library& lib = library();
    if (lib.ok && handle_) {
        // nezha's MiDualCamBokehPlugin::DestroyBokeh calls Destory first and PreDestory after it,
        // on the same handle; the reverse order (run 16) made Destory read what PreDestory had
        // freed and crashed the service when the portrait session closed.
        int fin = lib.destroy(&handle_);
        int pre = lib.preDestroy(&handle_);
        LOGI("destroy %s: Destory %d, PreDestory %d", instance_.c_str(), fin, pre);
    }
    handle_ = nullptr;
    preLaunched_ = false;
    launchedWidth_ = launchedHeight_ = 0;
    depth_.clear();
    depth_.shrink_to_fit();
}

bool CapbokehPlugin::ensureLaunched(const nz::MiImage& main) {
    const Library& lib = library();
    if (!lib.ok) return false;
    if (!preLaunched_) {
        nz::BokehPreLaunch pre{};
        pre.paramsJson = kPreParams;
        pre.paramsDir = kParamsDir;
        int rc = lib.preLaunch(&handle_, &pre);
        LOGI("%s: PreLaunch %d, handle %p", instance_.c_str(), rc, handle_);
        if (rc != 0 || !handle_) return false;
        preLaunched_ = true;
    }
    if (launchedWidth_ == main.width && launchedHeight_ == main.height) return true;
    nz::BokehLaunch init{};
    init.paramsJson = kParams;
    init.mainWidth = static_cast<int32_t>(main.width);
    init.mainHeight = static_cast<int32_t>(main.height);
    init.mdMode = 0;
    int rc = lib.launch(&handle_, &init);
    LOGI("%s: Launch %ux%u: %d, handle %p", instance_.c_str(), main.width, main.height, rc, handle_);
    if (rc != 0 || !handle_) {
        launchedWidth_ = launchedHeight_ = 0;
        return false;
    }
    launchedWidth_ = main.width;
    launchedHeight_ = main.height;
    return true;
}

// 0 when the library rendered into `out`.
int CapbokehPlugin::render(const nz::MiImage& main, const ImageParams& depthParams, const nz::MiImage& out) {
    nz::MiImage depth;
    if (!toMiImage(depthParams, &depth)) {
        LOGW("%s: depth input without an address or of format %#x", instance_.c_str(), field<uint32_t>(depthParams, 0));
        return -1;
    }
    // The packet's size: the Y16 image the engine allocated (the depth library writes its packet
    // into it); the valid length is in the packet's header. The engine's stride is in bytes or in
    // samples: a value below two bytes per sample is taken as samples.
    size_t rowBytes = depth.stride[0] >= 2 * depth.width ? depth.stride[0] : static_cast<size_t>(depth.stride[0]) * 2;
    size_t capacity = rowBytes * depth.scanline[0];
    if (capacity < nz::kDepthHeaderLength + 4) {
        LOGW("%s: depth buffer of %zu bytes", instance_.c_str(), capacity);
        return -1;
    }
    int32_t length = readInt(depth.plane[0], nz::kDepthHeaderLength);
    if (length <= 0 || static_cast<size_t>(length) > capacity) {
        LOGI("%s: no depth (packet length %d): the photo goes out without blur", instance_.c_str(), length);
        return -1;
    }
    if (!ensureLaunched(main)) return -1;
    // The library appends its bokeh data to the packet: a private copy of the whole buffer.
    depth_.assign(depth.plane[0], depth.plane[0] + capacity);
    nz::MiImage depthCopy = depth;
    // nezha's ProcessBokeh moves the depth image's plane past the 152-byte header before the call
    // (plane[0] += 152): the library decodes its tagged blocks (MCBOKEHSOT, the encoded MCBOKEHINTF,
    // ...) from there. From the header on (run 22) it found no MCBOKEHINTF and CalInterface failed.
    depthCopy.plane[0] = depth_.data() + nz::kDepthHeaderSize;
    depthCopy.fd[0] = -1;

    nz::BokehEffect effect{};
    effect.blurLevel = propertyInt("persist.vendor.camera.hyos.bokeh.level", kDefaultBlurLevel);
    effect.focusX = static_cast<int32_t>(main.width / 2);
    effect.focusY = static_cast<int32_t>(main.height / 2);
    effect.unknown44 = 4;
    nz::MiImage mainIn = main, mainOut = out;
    nz::BokehImages images{};
    images.mainIn = &mainIn;
    images.depth = &depthCopy;
    images.depthLength = length;
    images.mainOut = &mainOut;
    images.outBokehLength = &effect.outBokehLength;
    images.evxLuminance = 1.0f;

    struct timespec t0, t1;
    clock_gettime(CLOCK_MONOTONIC, &t0);
    int rc = library().process(&handle_, &effect, &images);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double ms = (t1.tv_sec - t0.tv_sec) * 1e3 + (t1.tv_nsec - t0.tv_nsec) / 1e6;
    LOGI("%s: Process %d in %.0f ms (main %ux%u, depth %ux%u packet %d, blur level %d, bokeh data %d)",
         instance_.c_str(), rc, ms, main.width, main.height, depth.width, depth.height, length, effect.blurLevel,
         effect.outBokehLength);
    if (rc != 0 || effect.outBokehLength < 0) return -1;
    // Diagnostics: how much the render changed the luma (a 64x48 sample grid), and the share of
    // samples that changed, so a pass-through is visible in the log.
    if (main.plane[0] && out.plane[0]) {
        uint64_t sum = 0;
        int changed = 0, samples = 0;
        for (uint32_t gy = 0; gy < 48; ++gy) {
            uint32_t y = (2 * gy + 1) * main.height / 96;
            for (uint32_t gx = 0; gx < 64; ++gx) {
                uint32_t x = (2 * gx + 1) * main.width / 128;
                int a = main.plane[0][static_cast<size_t>(y) * main.stride[0] + x];
                int b = out.plane[0][static_cast<size_t>(y) * out.stride[0] + x];
                int d = a > b ? a - b : b - a;
                sum += d;
                changed += d > 2;
                ++samples;
            }
        }
        LOGI("%s: render changed the luma by %.2f on average, %d%% of %d samples", instance_.c_str(),
             static_cast<double>(sum) / samples, changed * 100 / samples, samples);
    }
    // As nezha's plugin: the tap point and the appended data go into the packet header.
    writeInt(depth_.data(), nz::kDepthHeaderFocusX, effect.focusX);
    writeInt(depth_.data(), nz::kDepthHeaderFocusY, effect.focusY);
    writeInt(depth_.data(), nz::kDepthHeaderLength, length + effect.outBokehLength);
    return 0;
}

int CapbokehPlugin::processRequest(hyos::rodin::ProcessRequestInfo* info) {
    std::lock_guard<std::mutex> guard(lock_);
    ++requests_;
    const ImageParams* mainParams = hyos::rodin::first(info->inputBuffersMap, 0);
    const ImageParams* depthParams = hyos::rodin::first(info->inputBuffersMap, 1);
    const ImageParams* outParams = hyos::rodin::first(info->outputBuffersMap, 0);
    const ImageParams* origParams = hyos::rodin::first(info->outputBuffersMap, 1);
    LOGI("%s: request %" PRIu64 ": main %s, depth %s, outputs %s/%s", instance_.c_str(), requests_,
         mainParams ? "yes" : "no", depthParams ? "yes" : "no", outParams ? "yes" : "no", origParams ? "yes" : "no");
    nz::MiImage main, out, orig;
    if (!mainParams || !toMiImage(*mainParams, &main) || main.planeCount != 2) {
        LOGE("%s: no usable main image (format %#x)", instance_.c_str(), mainParams ? field<uint32_t>(*mainParams, 0) : 0);
        return -1;
    }
    swapChroma(main);
    if (origParams && toMiImage(*origParams, &orig) && orig.planeCount == 2) copyYuv(main, orig);
    if (!outParams || !toMiImage(*outParams, &out) || out.planeCount != 2) {
        LOGW("%s: no usable portrait output", instance_.c_str());
        return 0;
    }
    if (!depthParams || render(main, *depthParams, out) != 0) copyYuv(main, out);
    return 0;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int miviconnect(mialgo2::ProviderManager* manager) {
    auto* provider = new hyos::rodin::Provider<CapbokehPlugin>("com.xiaomi.plugin.capbokeh");
    manager->add(reinterpret_cast<mialgo2::Provider*>(provider));
    LOGI("HyOS990 capbokeh plugin registered (nezha bokeh library)");
    return 1;
}
