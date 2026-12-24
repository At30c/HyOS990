// HyOS990: device probe of the Exynos MIVI adapter sessions (plan step 4), without the MIVI core:
// it opens a camera through our adapter (getAdapterProviderInstance), configures one YUV output
// stream, allocates its buffers with AHardwareBuffer, runs a preview-like request loop and checks
// shutters, results and returned buffers. Optionally writes the last frame (planes as they are)
// for a visual check.
// Usage: hyos_micam_probe [--camera ID] [--frames N] [--size WxH] [--dump FILE] [--preview 1]
//                         [--zoom RATIO] [--crop RATIO] [--fps N] [--sweep R1,R2,...]
//                         [--yuv N] [--yuvsize WxH] [--raw 1]
// --raw 1 makes the --yuv streams RAW16 (RAW_SENSOR, --yuvsize) and prints statistics of one
// frame near the end (rawStats), written to <dump>.raw16 with --dump. --rawcount N takes N
// consecutive frames (<dump>.raw16, <dump>-1.raw16, ...), for temporal noise.
// --iso N --exposure MS turn AE off with that sensitivity and exposure time (RAW calibration).
// --crop sets the crop region ratio apart from --zoom (default: the --zoom ratio).
// --fps fixes android.control.aeTargetFpsRange to [N, N].
// --flip N sets samsung.android.scaler.flipMode to N in every request (the MCSC mirror of the Samsung
// HAL; the front camera declares the modes 0 and 1), to see which axis and which streams it flips.
// --flipat N sends flipMode 0 before request N and 1 from it, in one session (one scene): with --dump the
// frame before the switch goes to <dump>.before and the last one to <dump>. --flipmode M switches to M
// instead of 1 (the HAL reads the tag's first byte: 1 horizontal, 2 vertical, 3 both, in sensor axes).
// --stillat N sends request N with the STILL_CAPTURE intent (the adapter keeps it only with
// /data/vendor/camera/hyos_still_reprocess), times its buffer and writes it to <dump>.still.
// --stillcount K sends K consecutive STILL_CAPTURE requests from --stillat (a burst, for the ISP
// multi-frame still test of 23/12/2026) and writes the --yuv stream frame of each to <dump>.still<i>.
// --video 1 configures a recording-like stream (IMPLEMENTATION_DEFINED, video encoder usage) instead;
// --video 2 the same usage on a YCbCr_420_888 stream.
// --yuv N adds N CPU YUV streams (--yuvsize, default 4032x3024) with a buffer in every request
// while one is free, and counts the buffers each gives back (the MIVI photo mode configures two).
// --zoom sets samsung.android.scaler.zoomRatio, android.control.zoomRatio and a centered
// android.scaler.cropRegion in the requests.
// --sweep R1,R2,... gives every request its own zoom ratio, linear along the points over the
// frames (android.control.zoomRatio and the Samsung tag, whole-array crop region), e.g. 1,6,1 to
// cross the seamless zoom camera's wide -> tele -> wide switch (08/12/2026: zooming back out in
// the app hung ISP0 right after the wide sensor left standby, and the Samsung camera driver's
// IS_SHOT_TIMEOUT S2D reset the phone).
// --preview 1 configures an app-like preview stream (IMPLEMENTATION_DEFINED, GPU and composer usage)
// instead of a CPU YUV one: the Samsung logical cameras (seamless zoom 20) need a real preview
// stream for their dual reference size (08/12/2026: a CPU YUV stream became PREVIEW_CB and
// configure_streams failed in setDualSolutionRefSize).
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamProbe"

#include <android/hardware_buffer.h>
#include <cutils/native_handle.h>

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include <system/camera_metadata.h>
#include <system/graphics.h>

#include "micam_adapter/abi.h"

using namespace micam;

// vndk/hardware_buffer.h (LLNDK, libnativewindow), not in the NDK headers.
extern "C" const native_handle_t* AHardwareBuffer_getNativeHandle(const AHardwareBuffer* buffer);

namespace {

struct Options {
    int camera = 0;
    int frames = 60;
    uint32_t width = 0, height = 0;
    const char* dump = nullptr;
    bool preview = false;
    float zoom = 0.0f;  // 0: the template's zoom
    int fps = 0;        // 0: the template's AE target fps range
    int results = 0;    // --results N: print every entry of results N to N+3 (partials included)
    float crop = 0.0f;  // 0: the crop region follows --zoom
    std::vector<float> sweep;  // --sweep zoom points (every request carries its own zoom)
    int yuv = 0;  // extra CPU YUV streams (--yuv)
    int physical = -1;  // --physical: physical camera id of the extra streams (a logical camera's slave)
    bool raw = false;  // --raw 1: the extra streams are RAW16 (RAW_SENSOR) instead of YUV
    int rawCount = 1;  // --rawcount: consecutive RAW frames analysed and written
    int iso = 0;              // --iso with --exposure: manual exposure (AE off)
    int64_t exposureNs = 0;   // --exposure, in nanoseconds
    int flip = -1;            // --flip N: samsung.android.scaler.flipMode in every request (-1: not set)
    int flipAt = 0;           // --flipat N: flipMode 0 before request N and 1 from it (one session, one scene)
    int flipMode = 1;         // --flipmode M: the mode --flipat switches to (the HAL takes 1 H, 2 V, 3 both)
    int stillAt = -1;         // --stillat N: request N goes with the STILL_CAPTURE intent (reprocessing test)
    int stillCount = 1;       // --stillcount K: requests stillAt .. stillAt+K-1 go as STILL_CAPTURE (a burst)
    bool video = false;       // --video 1: a recording-like stream (IMPLEMENTATION_DEFINED, video encoder usage)
    int videoKind = 0;        // --video value: 1 IMPLEMENTATION_DEFINED, 2 YCbCr_420_888
    uint32_t yuvWidth = 4032, yuvHeight = 3024;
};

// Vendor tag id by section and name, through the global vendor tag ops the adapter installs
// (a scan of the vendor sections; no reverse lookup exists in libcamera_metadata).
bool findVendorTag(const char* section, const char* name, uint32_t& tag) {
    for (uint32_t s = 0x8000; s < 0x8100; ++s) {
        const char* sn = get_camera_metadata_section_name(s << 16);
        if (sn == nullptr || strcmp(sn, section) != 0) continue;
        for (uint32_t i = 0; i < 0x400; ++i) {
            const char* tn = get_camera_metadata_tag_name((s << 16) | i);
            if (tn != nullptr && strcmp(tn, name) == 0) {
                tag = (s << 16) | i;
                return true;
            }
        }
    }
    return false;
}

// Sets a float tag in a copy of the settings (added when missing).
void setFloat(camera_metadata_t*& meta, uint32_t tag, float value) {
    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(meta, tag, &e) == 0) {
        update_camera_metadata_entry(meta, e.index, &value, 1, nullptr);
        return;
    }
    camera_metadata_t* bigger = allocate_camera_metadata(get_camera_metadata_entry_count(meta) + 4,
                                                         get_camera_metadata_data_count(meta) + 64);
    append_camera_metadata(bigger, meta);
    free_camera_metadata(meta);
    meta = bigger;
    add_camera_metadata_entry(meta, tag, &value, 1);
}

// Sets a tag of any type in a copy of the settings (added when missing).
void setRaw(camera_metadata_t*& meta, uint32_t tag, const void* values, size_t count) {
    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(meta, tag, &e) == 0) {
        update_camera_metadata_entry(meta, e.index, values, count, nullptr);
        return;
    }
    camera_metadata_t* bigger = allocate_camera_metadata(get_camera_metadata_entry_count(meta) + 4,
                                                         get_camera_metadata_data_count(meta) + 64);
    append_camera_metadata(bigger, meta);
    free_camera_metadata(meta);
    meta = bigger;
    add_camera_metadata_entry(meta, tag, values, count);
}

// Sets an int32 array tag in a copy of the settings (added when missing).
void setInt32s(camera_metadata_t*& meta, uint32_t tag, const int32_t* values, size_t count) {
    camera_metadata_entry_t e;
    if (find_camera_metadata_entry(meta, tag, &e) == 0) {
        update_camera_metadata_entry(meta, e.index, values, count, nullptr);
        return;
    }
    camera_metadata_t* bigger = allocate_camera_metadata(get_camera_metadata_entry_count(meta) + 4,
                                                         get_camera_metadata_data_count(meta) + 64);
    append_camera_metadata(bigger, meta);
    free_camera_metadata(meta);
    meta = bigger;
    add_camera_metadata_entry(meta, tag, values, count);
}

class Callback final : public IMicamDeviceCallback {
public:
    void processCaptureResult(const std::vector<CaptureResult>& results) override {
        std::lock_guard lock(lock_);
        for (const auto& r : results) {
            if (r.result && !r.result->isEmpty()) {
                ++metadata;
                if (dumpResults > 0 && metadata >= dumpResults && metadata < dumpResults + 4) {
                    dumpAll(r.frameNumber, r.partialResult, r.result->toAndroidMeta());
                }
                logExposure(r.result->toAndroidMeta());
            }
            for (const auto& b : r.outputBuffers) {
                if (b.status != 0) ++bufferErrors;
                returned.push_back(b.bufferId);
            }
        }
        changed_.notify_all();
    }

    void notify(const std::vector<NotifyMsg>& msgs) override {
        std::lock_guard lock(lock_);
        for (const auto& m : msgs) {
            if (m.type == 2) {
                if (shutters == 0) firstShutter = m.msg.shutter.timestamp;
                lastShutter = m.msg.shutter.timestamp;
                ++shutters;
            } else {
                ++errors;
                printf("  error %d on frame %u (stream %d)\n", m.msg.error.errorCode,
                       m.msg.error.frameNumber, m.msg.error.errorStreamId);
            }
        }
        changed_.notify_all();
    }

    void requestStreamBuffers(
            const std::vector<BufferRequest>&,
            std::function<void(BufferRequestStatus, const std::vector<StreamBufferRet>&)> done) override {
        done(BufferRequestStatus::FAILED_UNKNOWN, {});
    }

    void returnStreamBuffers(const std::vector<StreamBuffer>&) override {}

    // Waits for a returned buffer id; 0 on timeout.
    uint64_t take(int timeoutMs) {
        std::unique_lock lock(lock_);
        if (!changed_.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                               [this] { return !returned.empty(); })) {
            return 0;
        }
        uint64_t id = returned.front();
        returned.pop_front();
        return id;
    }

    // Exposure, sensitivity and AE state of the first results and then every 30th that has them.
    void logExposure(const camera_metadata* meta) {
        if (meta == nullptr) return;
        camera_metadata_ro_entry_t exposure, iso, ae;
        if (find_camera_metadata_ro_entry(meta, ANDROID_SENSOR_EXPOSURE_TIME, &exposure) != 0 ||
            exposure.count == 0) {
            return;
        }
        if (exposureResults++ % 30 != 0 && exposureResults > 3) return;
        const int32_t sensitivity =
                find_camera_metadata_ro_entry(meta, ANDROID_SENSOR_SENSITIVITY, &iso) == 0 && iso.count ? iso.data.i32[0] : -1;
        const int aeState =
                find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AE_STATE, &ae) == 0 && ae.count ? ae.data.u8[0] : -1;
        printf("  exposure %.3f ms, iso %d, ae state %d\n", exposure.data.i64[0] / 1e6, sensitivity, aeState);
        // The Samsung 3A values and the ones the adapter's "result"/"derive" statements add for the
        // RAW plugins (docs/micam-raw-plugins.md), to check their scales.
        static const struct {
            uint32_t tag;
            const char* name;
        } kShown[] = {
                {0x80000011, "samsung colorTemperature"}, {0x80000024, "samsung brightnessValue"},
                {0x80060000, "samsung gain"},             {0x80060005, "samsung captureTotalGain"},
                {ANDROID_SENSOR_DYNAMIC_BLACK_LEVEL, "dynamicBlackLevel"},
                {ANDROID_COLOR_CORRECTION_GAINS, "wb gains"},
                {0x80060010, "mtk aeSensorGain"},          {0x80060011, "mtk aeIspGain"},
                {0x8006000e, "mtk awbColorTemperature"},  {0x800b0020, "mtk rawBpp"},
        };
        for (const auto& s : kShown) {
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(meta, s.tag, &e) != 0 || e.count == 0) continue;
            printf("    %s:", s.name);
            for (size_t i = 0; i < e.count && i < 4; ++i) {
                if (e.type == TYPE_FLOAT) printf(" %.4g", e.data.f[i]);
                else if (e.type == TYPE_INT32) printf(" %d", e.data.i32[i]);
                else if (e.type == TYPE_BYTE) printf(" %u", e.data.u8[i]);
                else if (e.type == TYPE_INT64) printf(" %lld", static_cast<long long>(e.data.i64[i]));
            }
            printf("\n");
        }
    }

    // Every entry of a result, by name (vendor tags included): to find where the HAL reports a state.
    static void dumpAll(uint32_t frame, uint32_t partial, const camera_metadata* meta) {
        if (meta == nullptr) return;
        printf("  result of frame %u, partial %u:\n", frame, partial);
        for (size_t i = 0; i < get_camera_metadata_entry_count(meta); ++i) {
            camera_metadata_ro_entry_t e;
            if (get_camera_metadata_ro_entry(meta, i, &e) != 0) continue;
            const char* name = get_camera_metadata_tag_name(e.tag);
            const char* section = get_camera_metadata_section_name(e.tag);
            printf("    0x%08x %s.%s [%zu]:", e.tag, section ? section : "?", name ? name : "?", e.count);
            for (size_t k = 0; k < e.count && k < 12; ++k) {
                if (e.type == TYPE_FLOAT) printf(" %.4g", e.data.f[k]);
                else if (e.type == TYPE_INT32) printf(" %d", e.data.i32[k]);
                else if (e.type == TYPE_BYTE) printf(" %u", e.data.u8[k]);
                else if (e.type == TYPE_INT64) printf(" %lld", static_cast<long long>(e.data.i64[k]));
                else if (e.type == TYPE_DOUBLE) printf(" %.4g", e.data.d[k]);
                else if (e.type == TYPE_RATIONAL && e.data.r[k].denominator != 0)
                    printf(" %.4f", static_cast<double>(e.data.r[k].numerator) / e.data.r[k].denominator);
            }
            printf("%s\n", e.count > 12 ? " ..." : "");
        }
    }

    int dumpResults = 0;
    int exposureResults = 0;
    std::mutex lock_;
    std::condition_variable changed_;
    std::deque<uint64_t> returned;
    int metadata = 0, shutters = 0, errors = 0, bufferErrors = 0;
    int64_t firstShutter = 0, lastShutter = 0;
};

// Picks the output size: the requested one if the camera lists it for YCbCr_420_888, else the
// listed size closest to 1280x720.
bool pickSize(const camera_metadata_t* meta, Options& o) {
    camera_metadata_ro_entry_t e;
    if (find_camera_metadata_ro_entry(meta, ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, &e) != 0) {
        return false;
    }
    uint32_t bestW = 0, bestH = 0;
    long best = -1;
    for (size_t i = 0; i + 3 < e.count; i += 4) {
        const int32_t* c = e.data.i32 + i;
        if (c[0] != HAL_PIXEL_FORMAT_YCbCr_420_888 ||
            c[3] != ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT) {
            continue;
        }
        if (o.width != 0 && static_cast<uint32_t>(c[1]) == o.width &&
            static_cast<uint32_t>(c[2]) == o.height) {
            return true;
        }
        long score = labs(c[1] * static_cast<long>(c[2]) - 1280L * 720L);
        if (best < 0 || score < best) {
            best = score;
            bestW = c[1];
            bestH = c[2];
        }
    }
    if (o.width != 0) printf("  %ux%u is not a YUV output size; using %ux%u\n", o.width, o.height, bestW, bestH);
    o.width = bestW;
    o.height = bestH;
    return best >= 0;
}

void dumpFrame(AHardwareBuffer* buffer, const char* path) {
    AHardwareBuffer_Planes planes;
    if (AHardwareBuffer_lockPlanes(buffer, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr,
                                   &planes) != 0) {
        printf("  dump: lock failed\n");
        return;
    }
    AHardwareBuffer_Desc d;
    AHardwareBuffer_describe(buffer, &d);
    // The chroma order the allocator gives this format (the HAL writes it whatever it is).
    if (planes.planeCount >= 3 && planes.planes[1].data != nullptr && planes.planes[2].data != nullptr) {
        const auto* cb = static_cast<const uint8_t*>(planes.planes[1].data);
        const auto* cr = static_cast<const uint8_t*>(planes.planes[2].data);
        printf("  layout of format 0x%x: Cb %s Cr (pixel stride %u, rows %u): %s\n", d.format, cb < cr ? "before" : "after",
               planes.planes[1].pixelStride, planes.planes[1].rowStride,
               planes.planes[1].pixelStride == 2 ? (cb < cr ? "NV12 (U-V)" : "NV21 (V-U)") : "planar");
    }
    FILE* f = fopen(path, "we");
    if (f != nullptr) {
        // I420-like layout: Y rows, then U and V subsampled, read through the plane strides.
        for (uint32_t y = 0; y < d.height; ++y) {
            fwrite(static_cast<uint8_t*>(planes.planes[0].data) + y * planes.planes[0].rowStride, 1,
                   d.width, f);
        }
        for (int p = 1; p <= 2 && p < static_cast<int>(planes.planeCount); ++p) {
            if (planes.planes[p].data == nullptr) break;  // the preview format may expose the luma only
            for (uint32_t y = 0; y < d.height / 2; ++y) {
                for (uint32_t x = 0; x < d.width / 2; ++x) {
                    fputc(static_cast<uint8_t*>(planes.planes[p].data)[y * planes.planes[p].rowStride +
                                                                       x * planes.planes[p].pixelStride],
                          f);
                }
            }
        }
        fclose(f);
        printf("  last frame written to %s (I420 %ux%u)\n", path, d.width, d.height);
    }
    AHardwareBuffer_unlock(buffer, nullptr);
}

// --raw: statistics of one RAW16 frame, per position of the 2x2 colour filter cell (the sensors
// are GRBG: 0 G, 1 R, 2 B, 3 G): low percentiles (black level), median, high values (white level
// and bit depth), the share of odd values (a shifted or scaled range has none) and the green
// level of the centre against the corners (vignetting left in the data or already corrected).
// The frame is written to <dump>.raw16 (little-endian, width x height, no padding).
void rawStats(AHardwareBuffer* buffer, const char* dump) {
    AHardwareBuffer_Desc d;
    AHardwareBuffer_describe(buffer, &d);
    void* data = nullptr;
    if (AHardwareBuffer_lock(buffer, AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN, -1, nullptr, &data) != 0 || !data) {
        printf("  raw: lock failed\n");
        return;
    }
    const uint16_t* px = static_cast<const uint16_t*>(data);
    const uint32_t w = d.width, h = d.height, stride = d.stride;
    printf("raw frame %ux%u stride %u format 0x%x\n", w, h, stride, d.format);
    std::vector<uint32_t> hist[4];
    for (auto& v : hist) v.assign(65536, 0);
    uint64_t odd[4] = {}, n[4] = {};
    for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
            const uint16_t v = px[static_cast<size_t>(y) * stride + x];
            const int c = (y & 1) * 2 + (x & 1);
            ++hist[c][v];
            odd[c] += v & 1;
            ++n[c];
        }
    }
    static const char* const kName[4] = {"Gr", "R", "B", "Gb"};
    for (int c = 0; c < 4; ++c) {
        const double pct[] = {0.0, 0.001, 0.01, 0.05, 0.5, 0.99, 0.999, 1.0};
        printf("  %-2s:", kName[c]);
        uint64_t acc = 0;
        size_t p = 0;
        for (uint32_t v = 0; v < 65536 && p < 8; ++v) {
            acc += hist[c][v];
            while (p < 8 && (acc > pct[p] * (n[c] - 1) || (pct[p] == 1.0 && acc == n[c]))) {
                printf(" p%g=%u", pct[p] * 100, v);
                ++p;
            }
        }
        printf("  odd %.1f%%\n", n[c] ? 100.0 * odd[c] / n[c] : 0.0);
    }
    // Green mean of a centre box and of the four corner boxes (a tenth of each side).
    auto meanGreen = [&](uint32_t x0, uint32_t y0) {
        const uint32_t bw = w / 10, bh = h / 10;
        uint64_t sum = 0, cnt = 0;
        for (uint32_t y = y0; y < y0 + bh; ++y)
            for (uint32_t x = x0; x < x0 + bw; ++x)
                if (((y & 1) * 2 + (x & 1)) % 3 == 0) sum += px[static_cast<size_t>(y) * stride + x], ++cnt;
        return cnt ? static_cast<double>(sum) / cnt : 0.0;
    };
    const double centre = meanGreen(w / 2 - w / 20, h / 2 - h / 20);
    const double corners = (meanGreen(0, 0) + meanGreen(w - w / 10, 0) + meanGreen(0, h - h / 10) +
                            meanGreen(w - w / 10, h - h / 10)) / 4;
    printf("  green centre %.1f, corners %.1f (corner/centre %.2f)\n", centre, corners,
           centre > 0 ? corners / centre : 0.0);
    if (dump != nullptr) {
        std::string path = std::string(dump) + ".raw16";
        if (FILE* f = fopen(path.c_str(), "we")) {
            for (uint32_t y = 0; y < h; ++y) fwrite(px + static_cast<size_t>(y) * stride, 2, w, f);
            fclose(f);
            printf("  raw frame written to %s\n", path.c_str());
        }
    }
    AHardwareBuffer_unlock(buffer, nullptr);
}

int run(const Options& options) {
    Options o = options;
    auto provider = getAdapterProviderInstance();
    std::vector<int> ids;
    provider->getCameraIdList(ids);
    printf("cameras:");
    for (int id : ids) printf(" %d", id);
    printf("\n");
    std::shared_ptr<IMicamDevice> device;
    if (provider->getDeviceInterface(o.camera, device) != OK || !device) {
        printf("FAIL: camera %d not found\n", o.camera);
        return 1;
    }
    std::shared_ptr<MiMetadata> characteristics;
    if (device->getCameraCharacteristics(characteristics) != OK || !pickSize(characteristics->toAndroidMeta(), o)) {
        printf("FAIL: no YUV output size\n");
        return 1;
    }
    {
        // Sensor facts for the RAW calibration (raw_calibrate takes the CFA and the white level).
        const camera_metadata_t* c = characteristics->toAndroidMeta();
        camera_metadata_ro_entry_t e;
        if (find_camera_metadata_ro_entry(c, ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT, &e) == 0 && e.count)
            printf("sensor cfa %u (0 RGGB, 1 GRBG, 2 GBRG, 3 BGGR)\n", e.data.u8[0]);
        if (find_camera_metadata_ro_entry(c, ANDROID_SENSOR_INFO_WHITE_LEVEL, &e) == 0 && e.count)
            printf("sensor white level %d\n", e.data.i32[0]);
        if (find_camera_metadata_ro_entry(c, ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, &e) == 0 && e.count == 2)
            printf("sensor pixel array %dx%d\n", e.data.i32[0], e.data.i32[1]);
    }
    auto callback = std::make_shared<Callback>();
    callback->dumpResults = o.results;
    std::shared_ptr<IMicamDeviceSession> session;
    int status = device->open(callback, session);
    if (status != OK || !session) {
        printf("FAIL: open camera %d: %d\n", o.camera, status);
        return 1;
    }
    std::shared_ptr<MiMetadata> settings;
    status = session->constructDefaultRequestSettings(RequestTemplate::PREVIEW, settings);
    if (status != OK) {
        printf("FAIL: default settings: %d\n", status);
        session->close();
        return 1;
    }
    {
        camera_metadata_ro_entry_t e;
        const camera_metadata* c = characteristics->toAndroidMeta();
        if (find_camera_metadata_ro_entry(c, ANDROID_CONTROL_ZOOM_RATIO_RANGE, &e) == 0 && e.count == 2)
            printf("zoom ratio range %.2f-%.2f\n", e.data.f[0], e.data.f[1]);
        if (find_camera_metadata_ro_entry(c, ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &e) == 0 && e.count == 1)
            printf("max digital zoom %.2f\n", e.data.f[0]);
        // Every characteristic whose name mentions zoom (the Samsung vendor keys included) and the
        // optics (focal length, sensor size, arrays, lens pose and intrinsics: the field of view
        // ratio between the lenses of the seamless zoom camera), and the colour data a RAW
        // development reads (colour transforms, forward matrices, calibration, illuminants).
        static const char* const kKeys[] = {"oom", "Lens", "FocalLength", "physicalSize", "ArraySize",
                                            "intrinsic", "pose", "ivalent", "olorTransform",
                                            "orwardMatrix", "alibrationTransform", "eferenceIlluminant"};
        for (size_t i = 0; i < get_camera_metadata_entry_count(c); ++i) {
            if (get_camera_metadata_ro_entry(c, i, &e) != 0) continue;
            const char* name = get_camera_metadata_tag_name(e.tag);
            bool wanted = false;
            for (const char* k : kKeys) wanted = wanted || (name != nullptr && strstr(name, k) != nullptr);
            if (!wanted) continue;
            const char* section = get_camera_metadata_section_name(e.tag);
            printf("  %s.%s:", section ? section : "?", name);
            for (size_t k = 0; k < e.count && k < 24; ++k) {
                if (e.type == TYPE_FLOAT) printf(" %.3f", e.data.f[k]);
                else if (e.type == TYPE_INT32) printf(" %d", e.data.i32[k]);
                else if (e.type == TYPE_BYTE) printf(" %u", e.data.u8[k]);
                else if (e.type == TYPE_INT64) printf(" %lld", static_cast<long long>(e.data.i64[k]));
                else if (e.type == TYPE_RATIONAL && e.data.r[k].denominator != 0)
                    printf(" %.4f", static_cast<double>(e.data.r[k].numerator) / e.data.r[k].denominator);
            }
            printf("%s\n", e.count > 24 ? " ..." : "");
        }
    }
    // --sweep: settings of one request at the given zoom ratio (android.control.zoomRatio, the
    // Samsung tag, whole-array crop region), on top of the template (and --fps).
    camera_metadata_ro_entry_t activeArray = {};
    find_camera_metadata_ro_entry(characteristics->toAndroidMeta(), ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE,
                                  &activeArray);
    uint32_t sweepSamsungZoom = 0;
    if (!o.sweep.empty()) findVendorTag("samsung.android.scaler", "zoomRatio", sweepSamsungZoom);
    const std::shared_ptr<MiMetadata> baseSettings = settings;
    auto sweepSettings = [&](float ratio) -> std::shared_ptr<MiMetadata> {
        camera_metadata_t* m = clone_camera_metadata(baseSettings->toAndroidMeta());
        if (o.fps > 0) {
            const int32_t range[2] = {o.fps, o.fps};
            setInt32s(m, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, range, 2);
        }
        setFloat(m, ANDROID_CONTROL_ZOOM_RATIO, ratio);
        if (sweepSamsungZoom != 0) setFloat(m, sweepSamsungZoom, ratio);
        if (activeArray.count == 4) {
            const int32_t crop[4] = {0, 0, activeArray.data.i32[2], activeArray.data.i32[3]};
            setInt32s(m, ANDROID_SCALER_CROP_REGION, crop, 4);
        }
        return std::make_shared<MiMetadata>(m, OWNERSHIP_TAKE);
    };
    // Zoom of request n: linear along the --sweep points, spread over the frames.
    auto sweepRatio = [&](uint32_t n) -> float {
        if (o.sweep.size() == 1 || o.frames < 2) return o.sweep[0];
        const float pos = static_cast<float>(n) * (o.sweep.size() - 1) / (o.frames - 1);
        const size_t k = std::min(static_cast<size_t>(pos), o.sweep.size() - 2);
        const float t = std::min(pos - k, 1.0f);
        return o.sweep[k] + (o.sweep[k + 1] - o.sweep[k]) * t;
    };

    camera_metadata_t* zoomed = nullptr;  // kept alive for the settings object
    const bool manual = o.iso > 0 && o.exposureNs > 0;
    if (o.zoom > 0.0f || o.fps > 0 || manual || o.flip >= 0) zoomed = clone_camera_metadata(settings->toAndroidMeta());
    uint32_t flipTag = 0;
    if (o.flip >= 0) {
        // The MCSC mirror of the Samsung HAL (front camera: flipAvailableModes [0 1]).
        if (findVendorTag("samsung.android.scaler", "flipMode", flipTag)) {
            const int32_t mode = o.flip;
            setInt32s(zoomed, flipTag, &mode, 1);
            printf("samsung.android.scaler.flipMode %d (tag 0x%x)\n", mode, flipTag);
        } else {
            printf("  samsung.android.scaler.flipMode not found\n");
        }
    }
    if (o.fps > 0) {
        const int32_t range[2] = {o.fps, o.fps};
        setInt32s(zoomed, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, range, 2);
        printf("ae target fps %d\n", o.fps);
    }
    if (manual) {
        const uint8_t aeOff = ANDROID_CONTROL_AE_MODE_OFF;
        const int32_t iso = o.iso;
        const int64_t exposure = o.exposureNs;
        const int64_t duration = std::max<int64_t>(exposure, 33333333);
        setRaw(zoomed, ANDROID_CONTROL_AE_MODE, &aeOff, 1);
        setRaw(zoomed, ANDROID_SENSOR_SENSITIVITY, &iso, 1);
        setRaw(zoomed, ANDROID_SENSOR_EXPOSURE_TIME, &exposure, 1);
        setRaw(zoomed, ANDROID_SENSOR_FRAME_DURATION, &duration, 1);
        printf("manual exposure: iso %d, %.3f ms\n", iso, exposure / 1e6);
    }
    if (!(o.zoom > 0.0f) && zoomed != nullptr) settings = std::make_shared<MiMetadata>(zoomed, OWNERSHIP_KEEP);
    if (o.zoom > 0.0f) {
        uint32_t samsungZoom = 0;
        if (findVendorTag("samsung.android.scaler", "zoomRatio", samsungZoom)) {
            setFloat(zoomed, samsungZoom, o.zoom);
        } else {
            printf("  samsung.android.scaler.zoomRatio not found\n");
        }
        setFloat(zoomed, ANDROID_CONTROL_ZOOM_RATIO, o.zoom);
        // The Samsung HAL zooms through the crop region (the app's Android 11 way): centered
        // active array divided by the ratio.
        camera_metadata_ro_entry_t active;
        if (find_camera_metadata_ro_entry(characteristics->toAndroidMeta(), ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE,
                                          &active) == 0 && active.count == 4) {
            const float want = o.crop > 0.0f ? o.crop : o.zoom;
            const float ratio = want < 1.0f ? 1.0f : want;  // under 1x: the whole array
            const int32_t w = static_cast<int32_t>(active.data.i32[2] / ratio) & ~1;
            const int32_t h = static_cast<int32_t>(active.data.i32[3] / ratio) & ~1;
            const int32_t crop[4] = {(active.data.i32[2] - w) / 2, (active.data.i32[3] - h) / 2, w, h};
            setInt32s(zoomed, ANDROID_SCALER_CROP_REGION, crop, 4);
            printf("crop region %d,%d %dx%d\n", crop[0], crop[1], crop[2], crop[3]);
        }
        settings = std::make_shared<MiMetadata>(zoomed, OWNERSHIP_KEEP);
        printf("zoom %.2f (samsung tag 0x%x)\n", o.zoom, samsungZoom);
    }
    // --flipat: the same settings with flipMode 1, sent once at that request (later ones repeat it).
    camera_metadata_t* flippedMeta = nullptr;
    std::shared_ptr<MiMetadata> flippedSettings;
    if (o.flipAt > 0 && flipTag != 0) {
        flippedMeta = clone_camera_metadata(settings->toAndroidMeta());
        const int32_t on = o.flipMode;
        setInt32s(flippedMeta, flipTag, &on, 1);
        flippedSettings = std::make_shared<MiMetadata>(flippedMeta, OWNERSHIP_KEEP);
        printf("flipMode %d from request %d\n", on, o.flipAt);
    }
    // --stillat: the settings with the STILL_CAPTURE intent for that request; the next one sends the
    // plain settings again (a request without settings repeats the last ones).
    camera_metadata_t* stillMeta = nullptr;
    std::shared_ptr<MiMetadata> stillSettings;
    if (o.stillAt >= 0) {
        stillMeta = clone_camera_metadata(settings->toAndroidMeta());
        const uint8_t intent = ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE;
        setRaw(stillMeta, ANDROID_CONTROL_CAPTURE_INTENT, &intent, 1);
        // High quality noise reduction and edge, as the MIVI core's photo requests: the Samsung HAL
        // routes a YCbCr_420_888 output of a third-party client through its capture (CALLBACK_STALL)
        // path only with STILL_CAPTURE and one of them (ExynosCameraRequest::needHQYuvCallback).
        const uint8_t hq = 2;
        setRaw(stillMeta, ANDROID_NOISE_REDUCTION_MODE, &hq, 1);
        setRaw(stillMeta, ANDROID_EDGE_MODE, &hq, 1);
        stillSettings = std::make_shared<MiMetadata>(stillMeta, OWNERSHIP_KEEP);
        printf("STILL_CAPTURE at request %d\n", o.stillAt);
    }

    StreamConfiguration config;
    Stream s = {};
    s.id = 0;
    s.streamType = 0;  // output
    s.width = o.width;
    s.height = o.height;
    // --video 2: the same usage on a YCbCr_420_888 stream (single-buffer, as the MIVI photo streams).
    s.format = o.preview || o.videoKind == 1 ? HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED : HAL_PIXEL_FORMAT_YCbCr_420_888;
    s.usage = o.video     ? (AHARDWAREBUFFER_USAGE_VIDEO_ENCODE | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN)
              : o.preview ? (AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY)
                          : AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    s.dataSpace = o.preview || o.video ? HAL_DATASPACE_UNKNOWN : HAL_DATASPACE_V0_JFIF;
    s.physicalCameraId = -1;
    s.groupId = -1;
    config.streams.push_back(s);
    for (int k = 1; k <= o.yuv; ++k) {
        Stream y = s;
        y.id = k;
        y.width = o.yuvWidth;
        y.height = o.yuvHeight;
        y.format = o.raw ? HAL_PIXEL_FORMAT_RAW16 : HAL_PIXEL_FORMAT_YCbCr_420_888;
        y.usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
        y.dataSpace = o.raw ? HAL_DATASPACE_ARBITRARY : HAL_DATASPACE_V0_JFIF;
        y.physicalCameraId = o.physical;
        config.streams.push_back(y);
    }
    config.operationMode = 0;
    config.streamConfigCounter = 1;
    HalStreamConfiguration halConfig;
    status = session->configureStreams(config, halConfig);
    if (status != OK || halConfig.streams.size() != config.streams.size()) {
        printf("FAIL: configure %ux%u (+%d YUV): %d\n", o.width, o.height, o.yuv, status);
        session->close();
        return 1;
    }
    const HalStream& hal = halConfig.streams[0];
    printf("stream %ux%u: format 0x%x, producer usage 0x%llx, max buffers %d\n", o.width, o.height,
           hal.overrideFormat, static_cast<unsigned long long>(hal.producerUsage), hal.maxBuffers);
    // Extra YUV streams: buffer ids k * 1000 + i + 1, free lists, returned counts.
    std::vector<std::vector<AHardwareBuffer*>> extra(o.yuv + 1);
    std::vector<std::deque<uint64_t>> extraFree(o.yuv + 1);
    std::vector<int> extraBack(o.yuv + 1, 0), extraSkipped(o.yuv + 1, 0);
    for (int k = 1; k <= o.yuv; ++k) {
        const HalStream& h = halConfig.streams[k];
        for (int i = 0; i < (h.maxBuffers > 0 ? h.maxBuffers : 4) + 2; ++i) {
            AHardwareBuffer_Desc d = {};
            d.width = o.yuvWidth;
            d.height = o.yuvHeight;
            d.layers = 1;
            d.format = h.overrideFormat;
            d.usage = h.producerUsage | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
            AHardwareBuffer* b = nullptr;
            if (AHardwareBuffer_allocate(&d, &b) != 0) break;
            extra[k].push_back(b);
            extraFree[k].push_back(k * 1000 + extra[k].size());
        }
        printf("yuv stream %d %ux%u: format 0x%x, max buffers %d, %zu allocated\n", k, o.yuvWidth, o.yuvHeight,
               h.overrideFormat, h.maxBuffers, extra[k].size());
    }

    // Buffers: max buffers of the HAL, allocated with the HAL format and both usages.
    int count = hal.maxBuffers > 0 ? hal.maxBuffers : 4;
    std::vector<AHardwareBuffer*> buffers;
    for (int i = 0; i < count; ++i) {
        AHardwareBuffer_Desc d = {};
        d.width = o.width;
        d.height = o.height;
        d.layers = 1;
        d.format = hal.overrideFormat;
        d.usage = hal.producerUsage | hal.consumerUsage | AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
        AHardwareBuffer* b = nullptr;
        if (AHardwareBuffer_allocate(&d, &b) != 0) {
            printf("FAIL: allocate buffer %d (format 0x%x)\n", i, d.format);
            session->close();
            return 1;
        }
        buffers.push_back(b);
    }

    uint32_t frame = 0;
    int submitted = 0, completed = 0;
    uint64_t stillBuffer = 0;  // --stillat: the buffer of the STILL_CAPTURE request, until it comes back
    std::vector<std::pair<uint64_t, int>> stillExtra;  // --stillcount: extra YUV buffer of each still request, its index
    std::chrono::steady_clock::time_point stillSent;
    auto submit = [&](uint64_t bufferId) -> bool {
        CaptureRequest r = {};
        r.frameNumber = frame++;
        r.inputBuffer.streamId = -1;
        r.inputBuffer.acquireFence = -1;
        r.inputBuffer.releaseFence = -1;
        StreamBuffer b = {};
        b.streamId = 0;
        b.bufferId = bufferId;
        b.buffer = AHardwareBuffer_getNativeHandle(buffers[bufferId - 1]);
        b.acquireFence = -1;
        b.releaseFence = -1;
        r.outputBuffers.push_back(b);
        for (int k = 1; k <= o.yuv; ++k) {
            if (extraFree[k].empty()) {
                ++extraSkipped[k];
                continue;
            }
            StreamBuffer e = b;
            e.streamId = k;
            e.bufferId = extraFree[k].front();
            extraFree[k].pop_front();
            e.buffer = AHardwareBuffer_getNativeHandle(extra[k][e.bufferId % 1000 - 1]);
            r.outputBuffers.push_back(e);
        }
        if (!o.sweep.empty()) {
            const float ratio = sweepRatio(r.frameNumber);
            r.settings = sweepSettings(ratio);
            if (r.frameNumber % 30 == 0) printf("request %u: zoom %.2f\n", r.frameNumber, ratio);
        } else {
            r.settings = r.frameNumber == 0 ? settings : nullptr;  // later requests repeat the settings
            if (flippedSettings && r.frameNumber == static_cast<uint32_t>(o.flipAt)) r.settings = flippedSettings;
            const int still = stillSettings ? static_cast<int>(r.frameNumber) - o.stillAt : -1;
            if (stillSettings && still >= 0 && still < o.stillCount) {
                r.settings = stillSettings;
                if (still == 0) {
                    stillBuffer = bufferId;
                    stillSent = std::chrono::steady_clock::now();
                }
                for (const auto& e : r.outputBuffers)
                    if (e.streamId == 1) stillExtra.emplace_back(e.bufferId, still);
            } else if (stillSettings && still == o.stillCount) {
                r.settings = settings;
            }
        }
        uint32_t processed = 0;
        int st = session->processCaptureRequest({r}, {}, processed);
        if (st != OK || processed != 1) {
            printf("FAIL: request %u: %d\n", r.frameNumber, st);
            return false;
        }
        ++submitted;
        return true;
    };
    bool ok = true;
    int rawDone = 0;  // --raw: RAW frames near the end analysed (--rawcount)
    for (int i = 0; i < count && submitted < o.frames && ok; ++i) ok = submit(i + 1);
    while (ok && completed < submitted) {
        uint64_t id = callback->take(3000);
        if (id == 0) {
            printf("FAIL: no buffer back after 3 s (%d of %d)\n", completed, submitted);
            ok = false;
            break;
        }
        if (id > 1000) {  // an extra YUV stream buffer
            const int k = static_cast<int>(id / 1000);
            for (auto it = stillExtra.begin(); it != stillExtra.end(); ++it) {
                if (it->first != id) continue;
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stillSent).count();
                printf("still %d (YUV stream): back %.0f ms after the first still\n", it->second, ms);
                if (o.dump != nullptr)
                    dumpFrame(extra[k][id % 1000 - 1], (std::string(o.dump) + ".still" + std::to_string(it->second)).c_str());
                stillExtra.erase(it);
                break;
            }
            ++extraBack[k];
            if (o.raw && k == 1 && completed + 2 + o.rawCount >= o.frames && rawDone < o.rawCount) {
                std::string name;
                if (o.dump != nullptr) {
                    name = o.dump;
                    if (rawDone > 0) name += "-" + std::to_string(rawDone);
                }
                rawStats(extra[k][id % 1000 - 1], o.dump != nullptr ? name.c_str() : nullptr);
                ++rawDone;
            }
            extraFree[k].push_back(id);
            continue;
        }
        ++completed;
        if (stillBuffer != 0 && id == stillBuffer) {
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - stillSent).count();
            printf("still request %d: buffer back after %.0f ms (completed %d)\n", o.stillAt, ms, completed);
            if (o.dump != nullptr) dumpFrame(buffers[id - 1], (std::string(o.dump) + ".still").c_str());
            stillBuffer = 0;
        }
        if (completed == o.frames && o.dump != nullptr) dumpFrame(buffers[id - 1], o.dump);
        if (o.flipAt > 1 && completed == o.flipAt - 1 && o.dump != nullptr)
            dumpFrame(buffers[id - 1], (std::string(o.dump) + ".before").c_str());
        if (submitted < o.frames) ok = submit(id);
    }
    session->flush();
    session->close();
    for (auto* b : buffers) AHardwareBuffer_release(b);
    for (int k = 1; k <= o.yuv; ++k) {
        printf("yuv stream %d: %d buffers back, %d requests without one\n", k, extraBack[k], extraSkipped[k]);
        for (auto* b : extra[k]) AHardwareBuffer_release(b);
    }
    settings.reset();
    if (zoomed != nullptr) free_camera_metadata(zoomed);

    std::lock_guard lock(callback->lock_);
    double seconds = (callback->lastShutter - callback->firstShutter) / 1e9;
    printf("frames %d/%d, shutters %d, results with metadata %d, errors %d, buffer errors %d", completed,
           o.frames, callback->shutters, callback->metadata, callback->errors, callback->bufferErrors);
    if (callback->shutters > 1 && seconds > 0) printf(", %.1f fps", (callback->shutters - 1) / seconds);
    printf("\n");
    ok = ok && completed == o.frames && callback->shutters >= o.frames && callback->errors == 0 &&
         callback->bufferErrors == 0;
    printf("%s camera %d\n", ok ? "PASS" : "FAIL", o.camera);
    return ok ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
    Options o;
    for (int i = 1; i + 1 < argc; i += 2) {
        std::string option = argv[i];
        if (option == "--camera") {
            o.camera = atoi(argv[i + 1]);
        } else if (option == "--frames") {
            o.frames = atoi(argv[i + 1]);
        } else if (option == "--size") {
            if (sscanf(argv[i + 1], "%ux%u", &o.width, &o.height) != 2) return 2;
        } else if (option == "--dump") {
            o.dump = argv[i + 1];
        } else if (option == "--yuv") {
            o.yuv = atoi(argv[i + 1]);
        } else if (option == "--physical") {
            o.physical = atoi(argv[i + 1]);
        } else if (option == "--raw") {
            o.raw = atoi(argv[i + 1]) != 0;
        } else if (option == "--rawcount") {
            o.rawCount = std::max(1, atoi(argv[i + 1]));
        } else if (option == "--iso") {
            o.iso = atoi(argv[i + 1]);
        } else if (option == "--exposure") {
            o.exposureNs = static_cast<int64_t>(strtod(argv[i + 1], nullptr) * 1e6);  // milliseconds
        } else if (option == "--yuvsize") {
            sscanf(argv[i + 1], "%ux%u", &o.yuvWidth, &o.yuvHeight);
        } else if (option == "--preview") {
            o.preview = atoi(argv[i + 1]) != 0;
        } else if (option == "--zoom") {
            o.zoom = strtof(argv[i + 1], nullptr);
        } else if (option == "--crop") {
            o.crop = strtof(argv[i + 1], nullptr);
        } else if (option == "--fps") {
            o.fps = atoi(argv[i + 1]);
        } else if (option == "--flip") {
            o.flip = atoi(argv[i + 1]);
        } else if (option == "--flipat") {
            o.flipAt = atoi(argv[i + 1]);
            if (o.flip < 0) o.flip = 0;
        } else if (option == "--flipmode") {
            o.flipMode = atoi(argv[i + 1]);
        } else if (option == "--stillat") {
            o.stillAt = atoi(argv[i + 1]);
        } else if (option == "--stillcount") {
            o.stillCount = std::max(1, atoi(argv[i + 1]));
        } else if (option == "--video") {
            o.videoKind = atoi(argv[i + 1]);
            o.video = o.videoKind != 0;
        } else if (option == "--results") {
            o.results = atoi(argv[i + 1]);
        } else if (option == "--sweep") {
            for (const char* p = argv[i + 1]; *p != '\0';) {
                char* end = nullptr;
                const float v = strtof(p, &end);
                if (end == p || v <= 0.0f) return 2;
                o.sweep.push_back(v);
                p = *end == ',' ? end + 1 : end;
                if (*end != ',' && *end != '\0') return 2;
            }
        } else {
            fprintf(stderr, "unknown option %s\n", option.c_str());
            return 2;
        }
    }
    if (argc % 2 == 0 || o.frames < 1) {
        fprintf(stderr, "usage: %s [--camera ID] [--frames N] [--size WxH] [--dump FILE] [--preview 1] [--zoom R]\n",
                argv[0]);
        return 2;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    return run(o);
}
