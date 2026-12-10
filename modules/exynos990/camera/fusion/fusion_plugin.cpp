// HyOS990: our own pass-through for the Samsung triple fusion UniPlugins (TriplePreviewPlugin,
// TripleCapturePlugin), which the Exynos camera HAL (libexynoscamera3.so) loads through
// libuniplugin.so for the seamless zoom logical camera 20. The Samsung plugin libraries are not
// shipped on the device; without them the HAL fails the first request of camera 20.
//
// Interface (reverse engineered from libuniplugin.so and libexynoscamera3.so, docs/camera-hyperos.md):
// - libuniplugin dlopens lib<name>_interface.so (RTLD_NOW | RTLD_GLOBAL), looks up
//   create_plugin_handle and calls it without arguments; the returned object is used only
//   through its vtable: [0] dtor, [1] deleting dtor (unload), [2] init(), [3] deinit(),
//   [4] process(), [5] set(int index, void* data), [6] get(int index, void* data); 0 is success.
// - set index 0 hands one source frame per call with the output buffer (FusionBuffer below): once
//   in single mode, twice in dual mode (master, then slave; both with index 0).
// - The HAL picks the lenses (m_opmodeByZoomRatio on the Samsung zoom ratio: ultra wide master
//   under 1x, wide up to 2x, tele from 2x; dual while near a switch) and crops each lens in the
//   ISP from the request crop region, which reaches the plugin as set 25 and must come back
//   through get 81 (one rect per lens), or the crop and statistics regions are empty (dark AE).
//   The slave lenses' rects are capped (rectMaxZoom_). The HAL follows the displayed camera
//   reported in get 87 (dispType).
//
// This version is a pass-through: it shows the master frame (no smooth transition), answers
// get 81 and get 87, and logs the first set/get calls of each index with a dump of their data.
// By At30c, GPL-3.0-or-later.
#include <android/log.h>
#include <dlfcn.h>
#include <cmath>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#ifndef FUSION_NAME
#define FUSION_NAME "TriplePreviewPlugin"
#endif
#define LOG_TAG "hyos_fusion"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

// set index 0 (ExynosCameraFusionWrapper::m_execute builds it on its stack).
struct FusionBuffer {
    int32_t cameraType;      // 0: UNI_PLUGIN_CAMERA_TYPE of the source
    int32_t pad0;
    uint8_t* srcY;           // 8
    uint8_t* srcUV;          // 16
    uint8_t* pad1;           // 24
    uint8_t* dstY;           // 32
    uint8_t* dstUV;          // 40
    uint8_t* pad2;           // 48
    int32_t srcFd[3];        // 56
    int32_t dstFd[3];        // 68
    int32_t srcFormat;       // 80: 3 for NV21, 9 otherwise
    int32_t dstFormat;       // 84
    int32_t srcWidth;        // 88: full width, also the stride
    int32_t srcHeight;       // 92
    int32_t dstWidth;        // 96
    int32_t dstHeight;       // 100
    int32_t pad3[2];         // 104
    int32_t srcWidth2;       // 112
    int32_t pad4;            // 116
    uint64_t camInfo;        // 120
    uint8_t pad5[32];        // 128
    int32_t index;           // 160: 0 main, 1 sub
    int32_t mode;            // 164
};
static_assert(sizeof(FusionBuffer) == 168, "FusionBuffer layout");
static_assert(__builtin_offsetof(FusionBuffer, srcFormat) == 80, "FusionBuffer layout");
static_assert(__builtin_offsetof(FusionBuffer, index) == 160, "FusionBuffer layout");

// get index 87 after process: m_execute hands the fusion wrapper's UniPluginDualCameraParam
// (wrapper+1672, read back by m_getCameraParam and ExynosCameraConfigurations::setFusionParam,
// whose log names the fields). set 87 (m_setDualSelectedCam) sends the same layout with only
// the selected camera filled in at +44.
struct DualCameraParam {
    int32_t dispType;        // 0: displayed camera, UNI_PLUGIN_CAMERA_TYPE (32 wide, 33 ultra wide, 36 tele)
    int32_t shift[2];        // 4
    int32_t previewShift[2]; // 12
    int32_t pad[5];          // 20
    int32_t switchTo;        // 40
    int32_t confirmSession;  // 44
    float zoom;              // 48
    float appliedZoom;       // 52
    int32_t pad2;            // 56
};
static_assert(sizeof(DualCameraParam) == 60, "DualCameraParam layout");
constexpr int kDualCameraParam = 87;

// set 25 hands the request crop (android.scaler.cropRegion, in wide active array coordinates) as
// {x1, y1, x2, y2}; get 81 (m_getActiveZoomInfo) reads four such rects at byte offsets 152, 168,
// 184 and 200 of a zeroed buffer and four ints at 216..228. The HAL makes them each lens's crop
// and statistics regions (and hands them back through set 81); zeros give empty regions and a
// dark AE. A pass-through answers the request crop.
constexpr int kActiveRect = 25;
constexpr int kActiveZoomInfo = 81;
constexpr size_t kActiveZoomRects = 152;
constexpr size_t kActiveZoomInfoSize = 232;

// set 89 describes one camera: UNI camera type at +0, sensor size at +44/+48.
constexpr int kCameraInfo = 89;
// UNI camera type of the wide camera (sensor 0; tele 33 is sensor 2, ultra wide 36 sensor 4).
constexpr int32_t kCamWide = 32;

int64_t nowUs() {
    timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000000LL + ts.tv_nsec / 1000;
}

void dump(const char* what, int index, const void* data, size_t size) {
    if (data == nullptr) {
        LOGI("%s %d: null", what, index);
        return;
    }
    const uint32_t* w = static_cast<const uint32_t*>(data);
    char line[8 * 9 + 1];
    for (size_t off = 0; off < size / 4; off += 8) {
        size_t n = 0;
        for (size_t i = off; i < off + 8 && i < size / 4; ++i)
            n += snprintf(line + n, sizeof(line) - n, "%08x ", w[i]);
        LOGI("%s %d +%03zu: %s", what, index, off * 4, line);
    }
}

// Nearest-neighbour copy of a semi-planar 4:2:0 frame (the chroma order is kept).
void copyFrame(const FusionBuffer& b) {
    const int sw = b.srcWidth, sh = b.srcHeight, dw = b.dstWidth, dh = b.dstHeight;
    if (b.srcY == nullptr || b.dstY == nullptr || sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0) return;
    if (sw == dw && sh == dh) {
        memcpy(b.dstY, b.srcY, static_cast<size_t>(sw) * sh);
        if (b.srcUV != nullptr && b.dstUV != nullptr) memcpy(b.dstUV, b.srcUV, static_cast<size_t>(sw) * sh / 2);
        return;
    }
    for (int y = 0; y < dh; ++y) {
        const uint8_t* s = b.srcY + static_cast<size_t>(y * sh / dh) * sw;
        uint8_t* d = b.dstY + static_cast<size_t>(y) * dw;
        for (int x = 0; x < dw; ++x) d[x] = s[x * sw / dw];
    }
    if (b.srcUV == nullptr || b.dstUV == nullptr) return;
    for (int y = 0; y < dh / 2; ++y) {
        const uint16_t* s = reinterpret_cast<const uint16_t*>(b.srcUV + static_cast<size_t>(y * sh / dh) * sw);
        uint16_t* d = reinterpret_cast<uint16_t*>(b.dstUV + static_cast<size_t>(y) * dw);
        for (int x = 0; x < dw / 2; ++x) d[x] = s[x * sw / dw];
    }
}

// Bilinear scale of the centered 1/ratio of a semi-planar 4:2:0 frame to the whole output: the
// digital zoom past what the HAL crops in the ISP. 16.16 fixed point; edges clamp.
void scalePlane(const uint8_t* src, int sw, int sh, int sstride, uint8_t* dst, int dw, int dh, int dstride,
                int channels, float ratio) {
    const float cw = sw / ratio, ch = sh / ratio;
    const float x0 = (sw - cw) / 2.0f, y0 = (sh - ch) / 2.0f;
    int xs[4096], xf[4096];
    if (dw > 4096) return;
    for (int x = 0; x < dw; ++x) {
        const float sx = x0 + (x + 0.5f) * cw / dw - 0.5f;
        int ix = static_cast<int>(sx);
        int f = static_cast<int>((sx - ix) * 65536.0f);
        if (sx < 0) ix = 0, f = 0;
        if (ix >= sw - 1) ix = sw - 2, f = 65536;
        xs[x] = ix;
        xf[x] = f;
    }
    for (int y = 0; y < dh; ++y) {
        const float sy = y0 + (y + 0.5f) * ch / dh - 0.5f;
        int iy = static_cast<int>(sy);
        int fy = static_cast<int>((sy - iy) * 65536.0f);
        if (sy < 0) iy = 0, fy = 0;
        if (iy >= sh - 1) iy = sh - 2, fy = 65536;
        const uint8_t* r0 = src + static_cast<size_t>(iy) * sstride;
        const uint8_t* r1 = r0 + sstride;
        uint8_t* d = dst + static_cast<size_t>(y) * dstride;
        for (int x = 0; x < dw; ++x) {
            const int fx = xf[x];
            for (int c = 0; c < channels; ++c) {
                const int i = xs[x] * channels + c;
                const int top = r0[i] * (65536 - fx) + r0[i + channels] * fx;
                const int bottom = r1[i] * (65536 - fx) + r1[i + channels] * fx;
                const int64_t v = (static_cast<int64_t>(top >> 8) * (65536 - fy) +
                                   static_cast<int64_t>(bottom >> 8) * fy) >> 24;
                d[x * channels + c] = static_cast<uint8_t>(v);
            }
        }
    }
}

// libyuv ScalePlane and UVScale (bilinear, NEON) from the vendor's libyuv.so, loaded on first use;
// the plain C scalePlane above took 15-25 ms per 1080p frame. Same use as the MIVI service scaler
// (micam_adapter service/scaler.cpp).
using PlaneScaleFn = void (*)(const uint8_t*, int, int, int, uint8_t*, int, int, int, int);
constexpr int kFilterBilinear = 2;

struct Yuv {
    PlaneScaleFn plane = nullptr, uv = nullptr;
};

const Yuv& yuv() {
    static const Yuv fns = [] {
        Yuv y;
        if (void* lib = dlopen("libyuv.so", RTLD_NOW | RTLD_LOCAL)) {
            y.plane = reinterpret_cast<PlaneScaleFn>(dlsym(lib, "ScalePlane"));
            y.uv = reinterpret_cast<PlaneScaleFn>(dlsym(lib, "UVScale"));
        }
        LOGI(FUSION_NAME ": libyuv %s", y.plane && y.uv ? "ScalePlane + UVScale" : "missing, C bilinear");
        return y;
    }();
    return fns;
}

void cropScaleFrame(const FusionBuffer& b, float ratio) {
    const int sw = b.srcWidth, sh = b.srcHeight, dw = b.dstWidth, dh = b.dstHeight;
    if (b.srcY == nullptr || b.dstY == nullptr || sw < 4 || sh < 4 || dw <= 0 || dh <= 0) return;
    const Yuv& y = yuv();
    if (y.plane != nullptr && y.uv != nullptr) {
        // The centered 1/ratio crop, on even luma coordinates so the chroma crop matches it.
        const int cw = (static_cast<int>(sw / ratio) + 1) & ~1, ch = (static_cast<int>(sh / ratio) + 1) & ~1;
        const int x0 = ((sw - cw) / 2) & ~1, y0 = ((sh - ch) / 2) & ~1;
        y.plane(b.srcY + static_cast<size_t>(y0) * sw + x0, sw, cw, ch, b.dstY, dw, dw, dh, kFilterBilinear);
        if (b.srcUV != nullptr && b.dstUV != nullptr)
            y.uv(b.srcUV + static_cast<size_t>(y0 / 2) * sw + x0, sw, cw / 2, ch / 2, b.dstUV, dw, dw / 2, dh / 2,
                 kFilterBilinear);
        return;
    }
    scalePlane(b.srcY, sw, sh, sw, b.dstY, dw, dh, dw, 1, ratio);
    if (b.srcUV != nullptr && b.dstUV != nullptr)
        scalePlane(b.srcUV, sw / 2, sh / 2, sw, b.dstUV, dw / 2, dh / 2, dw, 2, ratio);
}

// The Samsung zoom ratio of the last request, published by our MIVI adapter in the same process
// (hyos_micam_fusion_zoom in libmicamera_adapter.so); 0 when it is not there.
float requestedZoom() {
    using ZoomFn = float (*)();
    static ZoomFn fn = [] {
        void* sym = dlsym(RTLD_DEFAULT, "hyos_micam_fusion_zoom");
        if (sym == nullptr) {
            if (void* lib = dlopen("libmicamera_adapter.so", RTLD_NOW | RTLD_NOLOAD)) {
                sym = dlsym(lib, "hyos_micam_fusion_zoom");
            }
        }
        LOGI(FUSION_NAME ": adapter zoom %s", sym != nullptr ? "found" : "not found (no zoom past the ISP crop)");
        return reinterpret_cast<ZoomFn>(sym);
    }();
    return fn != nullptr ? fn() : 0.0f;
}

// Debug: with this file present (only the device test kit creates it), it holds up to four
// numbers, the maximum zoom of each get 81 rect (0: no limit), in place of the built-in limits.
constexpr const char* kRectsTrigger = "/data/local/tmp/hyos-micam/fusion.rects";

// Debug: with the trigger file present (only the device test kit creates it), one output frame
// (number read from the trigger, 50 when empty) is written next to it as Y then interleaved chroma.
constexpr const char* kDumpTrigger = "/data/local/tmp/hyos-micam/fusion.dump";
constexpr const char* kDumpFile = "/data/local/tmp/hyos-micam/fusion.yuv";

int dumpFrame() {
    FILE* trigger = fopen(kDumpTrigger, "re");
    if (trigger == nullptr) return 0;
    int frame = 0;
    if (fscanf(trigger, "%d", &frame) != 1 || frame <= 0) frame = 50;
    fclose(trigger);
    return frame;
}

void dumpOutput(const FusionBuffer& b) {
    FILE* f = fopen(kDumpFile, "we");
    if (f == nullptr) return;
    const size_t y = static_cast<size_t>(b.dstWidth) * b.dstHeight;
    fwrite(b.dstY, 1, y, f);
    if (b.dstUV != nullptr) fwrite(b.dstUV, 1, y / 2, f);
    fclose(f);
    LOGI(FUSION_NAME ": output frame written to %s (%dx%d, camera %d)", kDumpFile, b.dstWidth,
         b.dstHeight, b.cameraType);
}

class FusionPlugin {
public:
    FusionPlugin() { LOGI(FUSION_NAME ": created"); }
    virtual ~FusionPlugin() { LOGI(FUSION_NAME ": destroyed after %" PRIu64 " frames", frames_); }
    virtual int init() { LOGI(FUSION_NAME ": init"); return 0; }
    virtual int deinit() { LOGI(FUSION_NAME ": deinit"); return 0; }
    virtual int process() {
        const int64_t start = nowUs();
        // The master frame: the lens the HAL picked for the zoom (m_opmodeByZoomRatio: ultra wide
        // under 1x, wide up to 2x, tele from 2x).
        const int slot = haveBuffer_[0] || !haveBuffer_[1] ? 0 : 1;
        const FusionBuffer& main = buffers_[slot];
        bool changed = false;
        // The ISP crop stops at 8x (set 25); the rest of the requested zoom is cropped here.
        const float requested = requestedZoom();
        const float extra = requested > 0.0f ? requested / zoom() : 1.0f;
        if (haveBuffer_[slot]) {
            if (extra > 1.01f)
                cropScaleFrame(main, extra);
            else
                copyFrame(main);
            if ((extra > 1.01f) != extraZoom_) {
                extraZoom_ = extra > 1.01f;
                LOGI(FUSION_NAME ": plugin zoom %.2f (requested %.2f, ISP %.2f)", extra, requested, zoom());
            }
            changed = displayed_ != main.cameraType;
            displayed_ = main.cameraType;
        }
        ++frames_;
        if (frames_ == 1) dumpFrame_ = dumpFrame();
        if (dumpFrame_ > 0 && frames_ == static_cast<uint64_t>(dumpFrame_) && haveBuffer_[slot]) dumpOutput(main);
        if (frames_ <= 5 || frames_ % 300 == 0 || changed)
            LOGI(FUSION_NAME ": process %" PRIu64 ": cam %d (slot %d of %d/%d, zoom %.2f) %dx%d fmt %d -> %dx%d fmt %d, %" PRId64 " us",
                 frames_, main.cameraType, slot, haveBuffer_[0] ? buffers_[0].cameraType : 0,
                 haveBuffer_[1] ? buffers_[1].cameraType : 0, zoom(), main.srcWidth, main.srcHeight,
                 main.srcFormat, main.dstWidth, main.dstHeight, main.dstFormat, nowUs() - start);
        haveBuffer_[0] = haveBuffer_[1] = false;
        pending_ = 0;
        return 0;
    }
    virtual int set(int index, void* data) {
        if (index == 0 && data != nullptr) {
            const FusionBuffer* b = static_cast<const FusionBuffer*>(data);
            // In dual mode set 0 comes twice per frame, master then slave, both with index 0.
            const int slot = pending_++ == 0 ? 0 : 1;
            buffers_[slot] = *b;
            haveBuffer_[slot] = true;
        }
        if (index == kActiveRect && data != nullptr) {
            memcpy(activeRect_, data, sizeof(activeRect_));
            haveActiveRect_ = true;
        }
        if (index == kCameraInfo && data != nullptr) {
            const int32_t* info = static_cast<const int32_t*>(data);
            if (info[0] == kCamWide && info[11] > 0) wideWidth_ = info[11];
        }
        if (shouldLog(setCount_, index))
            dump(FUSION_NAME " set", index, data,
                 index == 0 ? 168 : index == kActiveZoomInfo ? kActiveZoomInfoSize : index == 11 ? 128 : 64);
        return 0;
    }
    virtual int get(int index, void* data) {
        if (index == kDualCameraParam && data != nullptr) {
            // The HAL follows dispType (setFusionParam): report the camera actually shown. The
            // selected camera of set 87 is only a hint (fixed 33 on some dual frames) and echoing
            // it made the HAL switch lenses and stall.
            auto* param = static_cast<DualCameraParam*>(data);
            if (displayed_ != 0) param->dispType = displayed_;
            param->zoom = zoom();
            param->appliedZoom = param->zoom;
        }
        if (index == kActiveZoomInfo && data != nullptr && haveActiveRect_) {
            uint8_t* info = static_cast<uint8_t*>(data);
            if (!rectLimitsRead_) readRectLimits();
            for (size_t i = 0; i < 4; ++i) {
                int32_t rect[4];
                limitRect(rectMaxZoom_[i], rectScale_[i], rect);
                mapRect(lensMap_[i], rect);
                memcpy(info + kActiveZoomRects + i * 16, rect, 16);
            }
        }
        if (shouldLog(getCount_, index))
            dump(FUSION_NAME " get", index, data, index == kActiveZoomInfo ? kActiveZoomInfoSize : 64);
        return 0;
    }

private:
    // Zoom ratio of the request: the wide active width over the crop width of set 25.
    float zoom() const {
        if (!haveActiveRect_) return 1.0f;
        const int32_t w = activeRect_[2] - activeRect_[0] + 1;
        return w > 0 ? static_cast<float>(wideWidth_) / w : 1.0f;
    }
    // The request crop for a lens whose picture is `scale` times larger than the wide one at the
    // same crop (zoomed by zoom() / scale), stopped at maxZoom (> 0), on the same center and kept
    // inside the wide active array ({x1, y1, x2, y2}, inclusive).
    void limitRect(float maxZoom, float scale, int32_t* out) const {
        memcpy(out, activeRect_, sizeof(activeRect_));
        float zoomed = zoom() / scale;
        if (maxZoom > 0.0f && zoomed > maxZoom) zoomed = maxZoom;
        if (zoomed < 1.0f) zoomed = 1.0f;
        if (std::fabs(zoomed - zoom()) < 0.001f) return;
        const int32_t rw = activeRect_[2] - activeRect_[0] + 1, rh = activeRect_[3] - activeRect_[1] + 1;
        if (rw <= 0 || rh <= 0) return;
        const int32_t w = static_cast<int32_t>(wideWidth_ / zoomed) & ~1;
        const int32_t h = static_cast<int32_t>(static_cast<int64_t>(w) * rh / rw) & ~1;
        const int32_t cx = (activeRect_[0] + activeRect_[2] + 1) / 2, cy = (activeRect_[1] + activeRect_[3] + 1) / 2;
        const int32_t wideHeight = wideWidth_ * 3 / 4;  // 4:3 sensors (4032x3024)
        int32_t x = cx - w / 2, y = cy - h / 2;
        if (x + w > wideWidth_) x = wideWidth_ - w;
        if (y + h > wideHeight) y = wideHeight - h;
        if (x < 0) x = 0;
        if (y < 0) y = 0;
        out[0] = x;
        out[1] = y;
        out[2] = x + w - 1;
        out[3] = y + h - 1;
    }
    // A rect in wide pixels ({x1, y1, x2, y2}) into the lens frame of `m`: scaled by m.pixels
    // around the frame centers, kept inside the lens frame (a crop wider than it becomes the whole
    // frame, same aspect).
    struct LensMap {
        float pixels;            // lens pixels per wide pixel (1: the wide rect as it is)
        int32_t width, height;   // lens frame
        float dx, dy;            // optical center offset against the wide, in wide pixels
    };
    void mapRect(const LensMap& m, int32_t* r) const {
        if (m.pixels == 1.0f || m.width <= 0 || m.height <= 0) return;
        const float wideHeight = wideWidth_ * 3.0f / 4.0f;
        const float cx = (r[0] + r[2] + 1) / 2.0f - wideWidth_ / 2.0f + m.dx, cy = (r[1] + r[3] + 1) / 2.0f - wideHeight / 2.0f + m.dy;
        float w = (r[2] - r[0] + 1) * m.pixels, h = (r[3] - r[1] + 1) * m.pixels;
        const float fit = std::fmin(1.0f, std::fmin(m.width / w, m.height / h));
        w *= fit;
        h *= fit;
        float x = m.width / 2.0f + cx * m.pixels - w / 2.0f, y = m.height / 2.0f + cy * m.pixels - h / 2.0f;
        x = std::fmax(0.0f, std::fmin(x, m.width - w));
        y = std::fmax(0.0f, std::fmin(y, m.height - h));
        r[0] = static_cast<int32_t>(x) & ~1;
        r[1] = static_cast<int32_t>(y) & ~1;
        r[2] = r[0] + (static_cast<int32_t>(w) & ~1) - 1;
        r[3] = r[1] + (static_cast<int32_t>(h) & ~1) - 1;
    }
    void readRectLimits() {
        rectLimitsRead_ = true;
        FILE* f = fopen(kRectsTrigger, "re");
        if (f != nullptr) {
            for (float& z : rectMaxZoom_)
                if (fscanf(f, "%f", &z) != 1) break;
            fclose(f);
        }
        LOGI(FUSION_NAME ": get 81 rect max zoom %.1f %.1f %.1f %.1f%s", rectMaxZoom_[0], rectMaxZoom_[1],
             rectMaxZoom_[2], rectMaxZoom_[3], f != nullptr ? " (test file)" : "");
    }
    static bool shouldLog(uint32_t* counts, int index) {
        if (index < 0 || index >= 128) return true;
        const uint32_t n = ++counts[index];
        return n <= 4 || n % 300 == 0;
    }
    FusionBuffer buffers_[2] = {};
    bool haveBuffer_[2] = {};
    int pending_ = 0;  // set 0 calls since the last process
    bool extraZoom_ = false;  // the plugin crops past the ISP crop
    int32_t displayed_ = 0;
    int32_t wideWidth_ = 4032;  // set 89 of the wide camera, +44 (sensor active width)
    int32_t activeRect_[4] = {};
    bool haveActiveRect_ = false;
    // Maximum zoom of each get 81 rect (0: the request crop). Rect 1 is the wide lens and rect 2
    // the tele (mapped on the device: each lens's 3AA crop followed its rect; rect 0 is taken as
    // the ultra wide, rect 3 is unknown). Past 2x the wide runs as the tele's slave while the
    // zoom changes, and its 3AA output is a quarter of its crop: at 5.7x and 6.9x (176 and 148 px
    // wide) ISP0 hung and the camera driver's IS_SHOT_TIMEOUT S2D reset the phone (08/12/2026).
    // The slave frame is not shown, so its crop stops at 4x (output 252 px or more).
    float rectMaxZoom_[4] = {4.0f, 4.0f, 0.0f, 0.0f};
    // Lens geometry of each rect: the HAL programs a lens's ISP crop with its rect as it is, in
    // that lens's sensor pixels. Measured on the device (08/12/2026; probe frames at 1.9x on the
    // wide and 2.1x on the tele, zoom and shift fitted by correlation): with the wide rect handed
    // to the tele, its picture was 2.44x the expected size and shifted. The tele (HAL camera 52)
    // is a 4864x3648 crop of the 64 MP sensor, 3.907 mm wide behind 5.9 mm; the wide is 4032x3024,
    // 7.258 mm behind 5.4 mm: (5.9 / 3.907 * 4864) / (5.4 / 7.258 * 4032) = 2.449 tele pixels per
    // wide pixel. So the tele rect is the wide rect scaled by 2.449 around the tele frame center
    // (and the tele covers the wide picture only from 2.03x). Fitted on the device the same day
    // across the switch (1.95x wide against 2.05x tele, a single-lens pair checked the fit to
    // 0.03 %): 2.420 and an optical center offset of (-20, 9) wide pixels leave a 0.1 % scale
    // error and about 6 px of shift. The offset is parallax, so it holds for room distances.
    LensMap lensMap_[4] = {{1.0f, 0, 0, 0, 0}, {1.0f, 0, 0, 0, 0}, {2.420f, 4864, 3648, -20.0f, 9.0f}, {1.0f, 0, 0, 0, 0}};
    float rectScale_[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    bool rectLimitsRead_ = false;
    uint64_t frames_ = 0;
    int dumpFrame_ = 0;
    uint32_t setCount_[128] = {};
    uint32_t getCount_[128] = {};
};

}  // namespace

extern "C" __attribute__((visibility("default"))) void* create_plugin_handle() {
    return new FusionPlugin();
}
