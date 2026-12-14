// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: com.xiaomi.plugin.capdepth for the Exynos MIVI stack, the CapdepthInstance node of the
// rear portrait photo graph (scripts/micam_stack.sh, dualbokehsnapshot.json), with rodin's plugin
// ABI (rodin_plugin.h). nezha's own plugin is built for the Qualcomm engine and crashed under
// rodin's (docs/micam-portrait.md), so this one calls nezha's depth library,
// libmiphone_capture_depth.so (CPU only), through its JSON API (nezha_depth.h), opened at run time,
// the way nezha's plugin does: PreLaunch with the pre-depth parameters and the model directory,
// Launch with the dual calibration and the main image size, Process per photo.
//
// Ports: input 0 the photo frames of both cameras (the bokeh MFNR photographer puts the master's
// and the ultra wide's frames on the same port; the master is the widest, the slave the first of
// another size), output 0 the depth packet (Y16 buffer, header + the library's data). When the
// library cannot run (missing, a frame missing, an error), the packet is empty (valid length 0)
// and our capbokeh sends the photo out without blur.
//
// Inputs nezha takes from its metadata are fixed here for now: focus point and AF window at the
// centre (as capbokeh), no faces, ISO 100, orientation 0, blur level as capbokeh. The calibration is
// /data/vendor/camera/com.xiaomi.dcal.hyos.data when present, else the stack's
// /odm/etc/camera/com.xiaomi.dcal.hyos.golden (nezha's wide/ultra wide factory file for now, so the
// depth geometry is not the S20+'s yet).
// By At30c, GPL-3.0-or-later.
#include <android/log.h>
#include <dlfcn.h>
#include <sys/system_properties.h>

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <string>
#include <vector>

#include "nezha_bokeh.h"
#include "nezha_depth.h"
#include "rodin_plugin.h"

#define LOG_TAG "HyosCapdepth"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace {

using hyos::rodin::field;
using hyos::rodin::ImageParams;
namespace nz = hyos::nezha;
using Json = nz::AispJson;

constexpr uint32_t kHalYuv420 = 0x23, kHalY16 = 0x20363159;
constexpr int kDefaultBlurLevel = 11;
constexpr int kFixedIso = 100;
constexpr const char kLibrary[] = "libmiphone_capture_depth.so";
constexpr const char kPreParams[] = "/odm/etc/camera/dualcam_predepth_params_pro.json";
constexpr const char kAssetDir[] = "/odm/etc/camera";
constexpr const char kParams[] = "/odm/etc/camera/dualcam_depth_params_pro.json";
constexpr const char* kCalibFiles[] = {
    "/data/vendor/camera/com.xiaomi.dcal.hyos.data",
    "/odm/etc/camera/com.xiaomi.dcal.hyos.golden",
};

struct Library {
    nz::DepthCallFn preLaunch = nullptr;
    nz::DepthCallFn launch = nullptr;
    nz::DepthProcessFn process = nullptr;
    nz::DepthDestroyFn preDestroy = nullptr;
    nz::DepthDestroyFn destroy = nullptr;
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
        lib.preLaunch = reinterpret_cast<nz::DepthCallFn>(dlsym(h, "MialgoCaptureDepthPreLaunch"));
        lib.launch = reinterpret_cast<nz::DepthCallFn>(dlsym(h, "MialgoCaptureDepthLaunch"));
        lib.process = reinterpret_cast<nz::DepthProcessFn>(dlsym(h, "MialgoCaptureDepthProcess"));
        lib.preDestroy = reinterpret_cast<nz::DepthDestroyFn>(dlsym(h, "MialgoCaptureDepthPreDestory"));
        lib.destroy = reinterpret_cast<nz::DepthDestroyFn>(dlsym(h, "MialgoCaptureDepthDestory"));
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

double nowMs() {
    timespec ts{};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

// A fixed-size char field of nezha's structures (json_filename, asset_path, dst_path,
// c_short_name): 256 unsigned bytes, the string then zeros.
Json byteArray(const char* text, size_t size = 256) {
    std::vector<uint8_t> bytes(size, 0);
    if (text) std::memcpy(bytes.data(), text, std::min(std::strlen(text), size - 1));
    return Json(bytes);
}

Json rect(float left, float top, float right, float bottom) {
    return Json{{"left", left}, {"top", top}, {"right", right}, {"bottom", bottom}};
}

int64_t address(const void* p) { return static_cast<int64_t>(reinterpret_cast<uintptr_t>(p)); }

// An engine YUV frame: one stride and one scanline; the chroma plane follows the luma when the
// engine gives no second address.
struct Frame {
    const ImageParams* params = nullptr;
    uint32_t width = 0, height = 0, stride = 0, scanline = 0;
    uint8_t* luma = nullptr;
    uint8_t* chroma = nullptr;
    int lumaFd = -1, chromaFd = -1;
};

bool toFrame(const ImageParams& p, Frame* f) {
    if (field<uint32_t>(p, 0) != kHalYuv420) return false;
    f->params = &p;
    f->width = field<uint32_t>(p, 4);
    f->height = field<uint32_t>(p, 8);
    f->stride = std::max(field<uint32_t>(p, 40), f->width);
    f->scanline = std::max(field<uint32_t>(p, 44), f->height);
    uint32_t planes = field<uint32_t>(p, 96);
    f->luma = field<uint8_t*>(p, 112);
    f->lumaFd = field<int>(p, 100);
    f->chroma = planes > 1 ? field<uint8_t*>(p, 120) : nullptr;
    f->chromaFd = planes > 1 ? field<int>(p, 104) : f->lumaFd;
    if (!f->chroma && f->luma) f->chroma = f->luma + static_cast<size_t>(f->stride) * f->scanline;
    return f->width && f->height && f->luma;
}

// The AIspImage of a 4:2:0 frame (two planes; the chroma plane is our NV12 copy).
Json yuvImage(const Frame& f, const uint8_t* chroma, uint32_t chromaStride) {
    Json img = {{"format", nz::kAispFormatYuv420}, {"pattern", -1}, {"elem_type", nz::kAispElem8},
                {"width", static_cast<int>(f.width)}, {"height", static_cast<int>(f.height)}};
    img["pitch"] = Json::array({static_cast<int>(f.stride), static_cast<int>(chromaStride), 0, 0});
    img["fd"] = Json::array({f.lumaFd, f.chromaFd, 0, 0});
    img["plane"] = Json::array({address(f.luma), address(chroma), int64_t{0}, int64_t{0}});
    return img;
}

Json emptyImage() {
    Json img = {{"format", 0}, {"pattern", 0}, {"elem_type", 0}, {"width", 0}, {"height", 0}};
    img["pitch"] = Json::array({0, 0, 0, 0});
    img["fd"] = Json::array({0, 0, 0, 0});
    img["plane"] = Json::array({int64_t{0}, int64_t{0}, int64_t{0}, int64_t{0}});
    return img;
}

int frameInfo(uint32_t width, uint32_t height) {
    float aspect = static_cast<float>(width) / static_cast<float>(std::max(height, 1u));
    auto near = [aspect](float target) { return std::fabs(aspect - target) <= 0.09f; };
    if (near(4.0f / 3.0f) || near(1.5f)) return nz::kFrameInfo4x3;
    if (near(16.0f / 9.0f)) return 2;
    return near(1.0f) ? 4 : 3;
}

class CapdepthPlugin : public hyos::rodin::Plugin {
public:
    int initialize(void* createInfo, hyos::rodin::MiaNodeInterface nodeInterface) override {
        Plugin::initialize(createInfo, nodeInterface);
        LOGI("initialize %s (%p): nezha capture depth", instance_.c_str(), this);
        return 0;
    }
    int processRequest(hyos::rodin::ProcessRequestInfo* info) override;
    void destroy() override {
        std::lock_guard<std::mutex> guard(lock_);
        release();
        LOGI("destroy %s after %" PRIu64 " requests", instance_.c_str(), requests_);
    }

private:
    bool ensureLaunched(uint32_t mainWidth, uint32_t mainHeight);
    void release();
    bool loadCalibration();
    // NV21 chroma (as the Samsung HAL fills the portrait ZSL frames) copied as NV12, the order of
    // YCbCr_420_888 the library expects; the engine's buffer is left as it is (capbokeh reads it).
    const uint8_t* nv12Chroma(const Frame& f, std::vector<uint8_t>* copy);

    std::mutex lock_;
    uint64_t requests_ = 0;
    void* handle_ = nullptr;
    bool preLaunched_ = false;
    uint32_t launchedWidth_ = 0, launchedHeight_ = 0;
    std::vector<uint8_t> calib_;
    std::vector<uint8_t> mainChroma_, auxChroma_;
};

bool CapdepthPlugin::loadCalibration() {
    if (!calib_.empty()) return true;
    for (const char* path : kCalibFiles) {
        FILE* file = fopen(path, "rb");
        if (!file) continue;
        std::vector<uint8_t> data(nz::kCalibSlotBytes + 1);
        size_t n = fread(data.data(), 1, data.size(), file);
        fclose(file);
        if (n == 0 || n > static_cast<size_t>(nz::kCalibSlotBytes)) {
            LOGW("%s: calibration %s has %zu bytes (1..%d expected)", instance_.c_str(), path, n, nz::kCalibSlotBytes);
            continue;
        }
        data.resize(n);
        calib_ = std::move(data);
        LOGI("%s: calibration %s (%zu bytes)", instance_.c_str(), path, n);
        return true;
    }
    LOGE("%s: no dual calibration file", instance_.c_str());
    return false;
}

void CapdepthPlugin::release() {
    const Library& lib = library();
    if (lib.ok && handle_) {
        if (launchedWidth_) lib.destroy(&handle_);
        if (handle_) lib.preDestroy(&handle_);
    }
    handle_ = nullptr;
    preLaunched_ = false;
    launchedWidth_ = launchedHeight_ = 0;
}

bool CapdepthPlugin::ensureLaunched(uint32_t mainWidth, uint32_t mainHeight) {
    const Library& lib = library();
    if (!lib.ok || !loadCalibration()) return false;
    if (!preLaunched_) {
        Json pre = {{"aisp_json_version", nz::kAispJsonVersion}};
        pre["json_filename"] = byteArray(kPreParams);
        pre["asset_path"] = byteArray(kAssetDir);
        double t = nowMs();
        int ret = lib.preLaunch(&handle_, &pre);
        if (ret != 0 || !handle_) {
            LOGE("%s: MialgoCaptureDepthPreLaunch = %d, handle %p", instance_.c_str(), ret, handle_);
            handle_ = nullptr;
            return false;
        }
        preLaunched_ = true;
        LOGI("%s: pre-launched in %.0f ms (handle %p)", instance_.c_str(), nowMs() - t, handle_);
    }
    if (launchedWidth_ == mainWidth && launchedHeight_ == mainHeight) return true;
    // nezha destroys a previous launch before launching with new parameters.
    if (launchedWidth_) lib.destroy(&handle_);
    launchedWidth_ = launchedHeight_ = 0;
    Json launch = {{"aisp_json_version", nz::kAispJsonVersion}};
    std::vector<uint8_t> slot(nz::kCalibSlotBytes, 0);
    std::memcpy(slot.data(), calib_.data(), calib_.size());
    launch["calib_buffer"] = Json(slot);
    std::fill(slot.begin(), slot.end(), 0);
    launch["calib_buffer_2"] = Json(slot);
    launch["calib_buffer_3"] = Json(slot);
    launch["calib_buffer_size"] = static_cast<int>(calib_.size());
    launch["json_filename"] = byteArray(kParams);
    launch["main_img_w"] = mainWidth;
    launch["main_img_h"] = mainHeight;
    launch["is_mirrored_input"] = false;
    launch["is_mdbokeh"] = false;
    launch["frame_info"] = frameInfo(mainWidth, mainHeight);
    launch["main_sensor_type"] = nz::kSensorWide;
    launch["aux_sensor_type"] = nz::kSensorUltraWide;
    launch["main_sensor_mode"] = 0;
    launch["aux_sensor_mode"] = 0;
    launch["depth_type"] = false;
    launch["simulation_info"] = int64_t{0};
    double t = nowMs();
    int ret = lib.launch(&handle_, &launch);
    if (ret != 0) {
        LOGE("%s: MialgoCaptureDepthLaunch(%ux%u) = %d", instance_.c_str(), mainWidth, mainHeight, ret);
        release();
        return false;
    }
    launchedWidth_ = mainWidth;
    launchedHeight_ = mainHeight;
    LOGI("%s: launched for %ux%u in %.0f ms", instance_.c_str(), mainWidth, mainHeight, nowMs() - t);
    return true;
}

const uint8_t* CapdepthPlugin::nv12Chroma(const Frame& f, std::vector<uint8_t>* copy) {
    size_t rowBytes = f.width & ~1u;
    copy->resize(rowBytes * (f.height / 2));
    for (uint32_t y = 0; y < f.height / 2; ++y) {
        const uint8_t* from = f.chroma + static_cast<size_t>(y) * f.stride;
        uint8_t* to = copy->data() + y * rowBytes;
        for (size_t x = 0; x + 1 < rowBytes; x += 2) {
            to[x] = from[x + 1];
            to[x + 1] = from[x];
        }
    }
    return copy->data();
}

int CapdepthPlugin::processRequest(hyos::rodin::ProcessRequestInfo* info) {
    std::lock_guard<std::mutex> guard(lock_);
    ++requests_;
    const ImageParams* out = hyos::rodin::first(info->outputBuffersMap, 0);
    if (!out) {
        LOGW("%s: request %" PRIu64 ": no depth output", instance_.c_str(), requests_);
        return 0;
    }
    uint8_t* packet = field<uint8_t*>(*out, 112);
    uint32_t outWidth = field<uint32_t>(*out, 4), outHeight = field<uint32_t>(*out, 8);
    uint32_t outStride = std::max(field<uint32_t>(*out, 40), outWidth);
    uint32_t outPitch = field<uint32_t>(*out, 0) == kHalY16 && outStride < 2 * outWidth ? outStride * 2 : outStride;
    size_t outBytes = static_cast<size_t>(outPitch) * std::max(field<uint32_t>(*out, 44), outHeight);
    if (!packet || outBytes < static_cast<size_t>(nz::kDepthHeaderBytes) + 4096) {
        LOGW("%s: depth output without an address or too small (%zu bytes)", instance_.c_str(), outBytes);
        return 0;
    }
    // An empty packet until the library succeeds: capbokeh then sends the photo without blur.
    std::memset(packet, 0, nz::kDepthHeaderBytes);

    // The master is the widest YUV frame, the slave the first one of another size.
    Frame main, aux;
    size_t frames = 0;
    for (uint32_t port : {0u, 1u}) {
        auto it = info->inputBuffersMap.find(port);
        if (it == info->inputBuffersMap.end()) continue;
        for (const ImageParams& p : it->second) {
            Frame f;
            if (!toFrame(p, &f)) continue;
            ++frames;
            if (!main.params || f.width > main.width) main = f;
        }
    }
    for (uint32_t port : {0u, 1u}) {
        auto it = info->inputBuffersMap.find(port);
        if (it == info->inputBuffersMap.end()) continue;
        for (const ImageParams& p : it->second) {
            Frame f;
            if (!aux.params && toFrame(p, &f) && f.width != main.width) aux = f;
        }
    }
    LOGI("%s: request %" PRIu64 ": %zu YUV frames, master %ux%u, slave %ux%u, depth out %ux%u (pitch %u)",
         instance_.c_str(), requests_, frames, main.width, main.height, aux.width, aux.height, outWidth, outHeight,
         outPitch);
    if (!main.params || !aux.params) {
        LOGW("%s: a camera's frame is missing: no depth", instance_.c_str());
        return 0;
    }
    if (!ensureLaunched(main.width, main.height)) return 0;

    int blurLevel = propertyInt("persist.vendor.camera.hyos.bokeh.level", kDefaultBlurLevel);
    int focusX = static_cast<int>(main.width / 2), focusY = static_cast<int>(main.height / 2);
    const uint8_t* mainUv = nv12Chroma(main, &mainChroma_);
    const uint8_t* auxUv = nv12Chroma(aux, &auxChroma_);

    // init_params.user_interface (nezha fills it from the request metadata).
    Json faceRects = Json::array(), faceBright = Json::array(), faceAngles = Json::array(), skin = Json::array();
    for (int i = 0; i < 50; ++i) {
        faceRects.push_back(rect(0, 0, 0, 0));
        faceBright.push_back(0.0f);
        faceAngles.push_back(Json{{"pitch", 0}, {"roll_angle", 0}, {"pose", 0}});
        skin.push_back(0);
    }
    Json faceInfo = {{"face_num", 0}};
    faceInfo["face_rect"] = std::move(faceRects);
    faceInfo["face_bright"] = std::move(faceBright);
    faceInfo["face_angle"] = std::move(faceAngles);
    faceInfo["skin_color"] = std::move(skin);
    Json ui = {{"af_code", 0}, {"aperture", blurLevel}, {"tof", 0}, {"motion_flag", 0}, {"phone_orientation", 0}};
    ui["face_info"] = std::move(faceInfo);
    ui["tp"] = Json{{"x", focusX}, {"y", focusY}};
    ui["af_rect"] = rect(main.width * 0.4f, main.height * 0.4f, main.width * 0.6f - 1, main.height * 0.6f - 1);

    Json init = {{"user_interface", std::move(ui)}};
    init["is_single_camera_depth"] = false;
    init["is_hot_mode"] = false;
    init["dst_path"] = byteArray(nullptr);
    init["c_short_name"] = byteArray(nullptr);
    init["is_user_touch"] = false;
    init["hdr_triggered"] = false;
    init["se_triggered"] = false;
    init["madrid_mode"] = 0;
    init["banding_tag"] = 0u;
    init["synchronize_gap"] = 0.0f;
    init["motion_speed"] = 0.0f;
    init["lux_idx"] = 0;
    init["full_main_size_width"] = static_cast<int>(main.width);
    init["full_main_size_height"] = static_cast<int>(main.height);
    init["full_aux_size_width"] = static_cast<int>(aux.width);
    init["full_aux_size_height"] = static_cast<int>(aux.height);
    init["zoom_ratio"] = 1.0f;

    Json mainParams = {{"plane_count", 2}};
    mainParams["img"] = yuvImage(main, mainUv, main.width & ~1u);
    mainParams["crop_region"] = rect(0, 0, main.width - 1.0f, main.height - 1.0f);
    mainParams["aisp_crop"] = rect(0, 0, 0, 0);
    mainParams["deghost_mask"] = emptyImage();
    mainParams["iso"] = kFixedIso;
    mainParams["is_deghost_triggered"] = false;

    Json auxParams = Json::object();
    auxParams["img"] = yuvImage(aux, auxUv, aux.width & ~1u);
    auxParams["crop_region"] = rect(0, 0, aux.width - 1.0f, aux.height - 1.0f);
    auxParams["iso"] = kFixedIso;

    Json in = {{"aisp_json_version", nz::kAispJsonVersion}};
    in["init_params"] = std::move(init);
    in["main_yuv_params"] = std::move(mainParams);
    in["slave_yuv_params"] = std::move(auxParams);

    // The output image: the engine's Y16 buffer behind the packet header.
    Json outImg = {{"format", nz::kAispFormatY16}, {"pattern", -1}, {"elem_type", nz::kAispElem16},
                   {"width", static_cast<int>(outWidth)}, {"height", static_cast<int>(outHeight)}};
    outImg["pitch"] = Json::array({static_cast<int>(outPitch), 0, 0, 0});
    outImg["fd"] = Json::array({field<int>(*out, 100), 0, 0, 0});
    outImg["plane"] = Json::array({address(packet + nz::kDepthHeaderBytes), int64_t{0}, int64_t{0}, int64_t{0}});
    Json result = {{"aisp_json_version", nz::kAispJsonVersion}};
    result["output"] = std::move(outImg);
    result["out_valid_size"] = nz::kDepthHeaderBytes;
    result["error_codes"] = Json::array({0, 0, 0, 0, 0, 0, 0, 0, 0, 0});

    double t = nowMs();
    int ret = library().process(&handle_, &in, &result);
    double ms = nowMs() - t;
    int valid = 0;
    auto size = result.find("out_valid_size");
    if (size != result.end() && size->is_number()) valid = size->get<int>();
    std::string errors;
    auto codes = result.find("error_codes");
    if (codes != result.end() && codes->is_array())
        for (const Json& e : *codes)
            if (e.is_number()) errors += std::to_string(e.get<int>()) + " ";
    if (ret != 0 || valid <= 0 || static_cast<size_t>(valid) > outBytes) {
        LOGE("%s: MialgoCaptureDepthProcess = %d in %.0f ms, valid length %d, error codes [ %s]", instance_.c_str(),
             ret, ms, valid, errors.c_str());
        // nezha starts the library again after a failed photo.
        release();
        return 0;
    }
    // The packet header, as nezha writes it after a successful process.
    auto put = [packet](int offset, int32_t value) { std::memcpy(packet + offset, &value, sizeof value); };
    put(0, nz::kDepthHeaderTag);
    put(4, nz::kDepthHeaderBytes);
    put(nz::kDepthHeaderFocusX, focusX);
    put(nz::kDepthHeaderFocusY, focusY);
    put(16, blurLevel);
    put(20, static_cast<int32_t>(outWidth));
    put(24, static_cast<int32_t>(outHeight));
    put(28, nz::kDepthHeaderField28);
    put(32, nz::kDepthHeaderField32);
    put(nz::kDepthHeaderLength, valid);
    LOGI("%s: depth in %.0f ms, valid length %d, error codes [ %s]", instance_.c_str(), ms, valid, errors.c_str());
    // Diagnostics: the tagged blocks ("MC" + capitals) in the packet. nezha's bokeh library looks
    // for MCBOKEHINTF or MCINTERFACE in it and fails ParseDepth -> CalInterface without one (run 18).
    std::string tags;
    int found = 0;
    for (int i = 0; i + 6 <= valid && found < 16; ++i) {
        if (packet[i] != 'M' || packet[i + 1] != 'C') continue;
        int n = 2;
        while (i + n < valid && n < 24 && ((packet[i + n] >= 'A' && packet[i + n] <= 'Z') || packet[i + n] == '_')) ++n;
        if (n < 6) continue;
        tags += std::string(reinterpret_cast<const char*>(packet + i), n) + "@" + std::to_string(i) + " ";
        ++found;
        i += n - 1;
    }
    LOGI("%s: packet tags [ %s]", instance_.c_str(), tags.c_str());
    for (int row = 0; row < 12 && nz::kDepthHeaderBytes + row * 32 < valid; ++row) {
        char hex[32 * 3 + 1] = {};
        const uint8_t* p = packet + nz::kDepthHeaderBytes + row * 32;
        for (int k = 0; k < 32; ++k) std::snprintf(hex + k * 3, 4, "%02x ", p[k]);
        LOGI("%s: packet +%d: %s", instance_.c_str(), nz::kDepthHeaderBytes + row * 32, hex);
    }
    return 0;
}

}  // namespace

extern "C" __attribute__((visibility("default"))) int miviconnect(mialgo2::ProviderManager* manager) {
    auto* provider = new hyos::rodin::Provider<CapdepthPlugin>("com.xiaomi.plugin.capdepth");
    manager->add(reinterpret_cast<mialgo2::Provider*>(provider));
    LOGI("HyOS990 capdepth plugin registered (nezha capture depth library)");
    return 1;
}
