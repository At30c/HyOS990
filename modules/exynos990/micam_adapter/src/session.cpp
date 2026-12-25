// HyOS990: MIVI device session over a Samsung camera3 device. By At30c, GPL-3.0-or-later.
//
// The camera3 side follows the AOSP HIDL camera3 device session (CameraDeviceSession 3.2-3.5,
// Apache-2.0): persistent camera3_stream_t objects per stream id, framework (consumer) usage in
// and HAL producer usage out, legacy data spaces towards the HAL, imported buffer handles cached
// per (stream, buffer id), and results translated back to the buffers the framework sent.
//
// Fences: the HAL gets its own duplicate of every acquire fence (camera3 closes it), and release
// fences from the HAL are waited for here and closed, so the framework always gets -1. This keeps
// fd ownership on each side of the boundary unambiguous.
#include "session.h"

#include <android/hardware_buffer.h>
#include <poll.h>
#include <linux/dma-buf.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cinttypes>
#include <cmath>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "log.h"

#include <system/camera_metadata.h>
#include <system/graphics.h>

#include "gralloc.h"
#include "hwscaler.h"
#include "metadata.h"

// libnativewindow, declared in the VNDK header vndk/hardware_buffer.h (not in the NDK headers used).
extern "C" const native_handle_t* AHardwareBuffer_getNativeHandle(const AHardwareBuffer* buffer);
// src/yuv_copy.cpp: a same-size semi-planar copy by layout, on the MSCL or the CPU.
extern "C" int hyos_micam_yuv_copy(const native_handle_t* src, const native_handle_t* dst, uint32_t width,
                                   uint32_t height, int srcVu, int dstVu);

namespace hyos::micam {

using namespace ::micam;

namespace {

constexpr int kFenceTimeoutMs = 3000;
// How long a request waits for the HAL to give a buffer back when the framework refuses one.
constexpr std::chrono::milliseconds kFetchWait{1000};

int toStatus(int err) {
    switch (err) {
        case 0: return OK;
        case -ENOSYS: return OPERATION_NOT_SUPPORTED;
        case -EBUSY: return CAMERA_IN_USE;
        case -EUSERS: return MAX_CAMERAS_IN_USE;
        case -EINVAL: return ILLEGAL_ARGUMENT;
        case -ENODEV: return CAMERA_DISCONNECTED;
        default: return INTERNAL_ERROR;
    }
}

// AOSP mapToLegacyDataspace: the V0 data spaces as the legacy values camera3 HALs expect.
android_dataspace_t toLegacyDataspace(int32_t dataSpace) {
    switch (dataSpace) {
        case HAL_DATASPACE_V0_SRGB_LINEAR: return HAL_DATASPACE_SRGB_LINEAR;
        case HAL_DATASPACE_V0_SRGB: return HAL_DATASPACE_SRGB;
        case HAL_DATASPACE_V0_JFIF: return HAL_DATASPACE_JFIF;
        case HAL_DATASPACE_V0_BT601_625: return HAL_DATASPACE_BT601_625;
        case HAL_DATASPACE_V0_BT601_525: return HAL_DATASPACE_BT601_525;
        case HAL_DATASPACE_V0_BT709: return HAL_DATASPACE_BT709;
        default: return static_cast<android_dataspace_t>(dataSpace);
    }
}

std::string physicalId(int32_t id) {
    return id >= 0 ? std::to_string(id) : std::string();
}

const camera_metadata_t* settingsOf(const std::shared_ptr<MiMetadata>& meta) {
    if (!meta || meta->isEmpty()) return nullptr;
    return meta->toAndroidMeta();
}

// A copy of `base` with the entries of `over` on top.
std::shared_ptr<MiMetadata> overlay(const camera_metadata_t* base, const camera_metadata_t* over) {
    if (base == nullptr) return nullptr;
    auto impl = Metadata::create(clone_camera_metadata(base));
    if (over != nullptr) {
        size_t count = get_camera_metadata_entry_count(over);
        for (size_t i = 0; i < count; ++i) {
            camera_metadata_ro_entry_t e;
            if (get_camera_metadata_ro_entry(over, i, &e) != 0) continue;
            impl->update(e.tag, const_cast<uint8_t*>(e.data.u8), e.type, e.count);
        }
    }
    return std::make_shared<MiMetadata>(impl);
}

// samsung.android.control.recordingMaxFps, a session key of the Samsung HAL
// (samsung.android.request.availableSessionKeys). configure_streams sizes the ISP buffers for the
// sensor mode of this frame rate; without it they are sized for 30 fps, and a 60 fps request then
// switches to the 4032x2268 sensor mode whose 3AA output buffers were never allocated (VIDIOC_QBUF
// EINVAL on 3AA_PREVIEW, every request failed, 06/12/2026).
constexpr uint32_t kSamsungRecordingMaxFps = 0x80000040;
// samsung.android.scaler.zoomRatio: the zoom of the Samsung seamless zoom camera 20 (0.5 to 30,
// 1.0 = wide). The HAL crops in the ISP only up to 8x (android.scaler.availableMaxDigitalZoom), so
// the MIVI service scaler crops the rest of each buffer (hyos_micam_fusion_crop below); the fusion
// plugin no longer crops, which zoomed twice past 8x (12/12/2026).
constexpr uint32_t kSamsungZoomRatio = 0x80040015;
// samsung.android.control.runningPhysicalId: the Samsung id (string) of the sensor a frame of the
// seamless zoom camera came from (resultCopy).
constexpr uint32_t kSamsungRunningPhysicalId = 0x8000003e;
std::atomic<float> gFusionZoom{0.0f};
// The zoom left past the HAL crop of each buffer handed to the seamless zoom camera, by DMA-BUF
// (inodeOf: by name since 23/12/2026; by the shared inode, the last request's zoom served every buffer):
// the MIVI service scaler crops it when that buffer is its source (hyos_micam_fusion_crop),
// since the app streams never pass through the fusion plugin, which only fills the anchor
// (08/12/2026). Only crops above 1 are kept.
std::mutex gCropLock;
std::unordered_map<uint64_t, float> gCropByInode;

// The identity of a buffer's DMA-BUF. On this 4.19 kernel every DMA-BUF file shares one anonymous
// inode (fstat gives the same st_ino for all; readlink names them `anon_inode:dmabuf_ion-<n>`, the
// ION buffer number), so the name tells them apart (23/12/2026: keyed by the inode, every buffer
// pointed to the last request's entry); other files keep their inode.
uint64_t inodeOf(int fd) {
    if (fd < 0) return 0;
    char path[32], name[128];
    snprintf(path, sizeof(path), "/proc/self/fd/%d", fd);
    const ssize_t length = readlink(path, name, sizeof(name) - 1);
    if (length > 0 && memmem(name, static_cast<size_t>(length), "dmabuf", 6) != nullptr) {
        uint64_t hash = 1469598103934665603ull;  // FNV-1a
        for (ssize_t i = 0; i < length; ++i) hash = (hash ^ static_cast<uint8_t>(name[i])) * 1099511628211ull;
        return hash | 1;
    }
    struct stat st;
    return fstat(fd, &st) == 0 ? static_cast<uint64_t>(st.st_ino) : 0;
}

void markCrop(buffer_handle_t handle, float crop) {
    if (handle == nullptr || handle->numFds < 1) return;
    const uint64_t inode = inodeOf(handle->data[0]);
    if (inode == 0) return;
    std::lock_guard lock(gCropLock);
    if (crop > 1.001f)
        gCropByInode[inode] = crop;
    else
        gCropByInode.erase(inode);
}

// The preview the ISP already writes (23/12/2026). The anchor stream (addAnchor) is a 1440x1080 or
// 1920x1080 output of the Samsung MCSC in every request, which the adapter used to drop, while the
// MIVI preview graph scaled the 12 MP YUV frame of the same request on the MSCL (two passes of about
// 9 and 10 ms per frame, service/scaler.cpp). For every core buffer handed to the HAL next to an
// anchor buffer, the anchor buffer and the frame are kept by the core buffer's DMA-BUF inode, and
// hyos_micam_anchor_copy (below) copies that frame's anchor into the preview buffer instead.
struct AnchorState {
    uint32_t frame = 0;
    bool ready = false;  // back from the HAL with status OK, its release fence consumed
    int pins = 0;        // copies in progress: the adapter does not hand a pinned buffer to the HAL
    // The buffer mapped once (mapAnchor): luma and interleaved chroma, which the HAL's preview
    // buffers keep in two DMA-BUFs (AHardwareBuffer_lockPlanes describes them as one plane).
    const uint8_t* y = nullptr;
    const uint8_t* uv = nullptr;
    uint32_t yStride = 0, uvStride = 0, width = 0, height = 0;
    bool vuOrder = false;
    int syncFd[2] = {-1, -1};  // the handle's DMA-BUFs, for DMA_BUF_IOCTL_SYNC around the CPU read
    void* map[2] = {nullptr, nullptr};
    size_t mapLength[2] = {0, 0};
};

// Maps an anchor buffer for the CPU copy (its imported `handle`, `width` x `height`). False when its
// layout is not a semi-planar 4:2:0 the mapper describes.
bool mapAnchor(buffer_handle_t handle, uint32_t width, uint32_t height, AnchorState* s) {
    YuvPlanes planes;
    if (handle == nullptr || handle->numFds < 1 || !yuvPlanesOf(handle, &planes)) return false;
    const int lumaFd = handle->data[0];
    const off_t lumaSize = lseek(lumaFd, 0, SEEK_END);
    const uint64_t lumaBytes = static_cast<uint64_t>(planes.lumaStride) * height;
    const uint64_t chromaBytes = static_cast<uint64_t>(planes.chromaStride) * (height / 2);
    if (lumaSize <= 0 || planes.lumaOffset < 0 || static_cast<uint64_t>(planes.lumaOffset) + lumaBytes > static_cast<uint64_t>(lumaSize)) {
        return false;
    }
    int chromaFd = lumaFd;
    uint64_t chromaAt = static_cast<uint64_t>(planes.chromaOffset);
    if (planes.chromaOffset < 0 || chromaAt + chromaBytes > static_cast<uint64_t>(lumaSize)) {
        // Arm's multi-plane layouts: the chroma in its own DMA-BUF (the second fd), from its start.
        if (handle->numFds < 2) return false;
        chromaFd = handle->data[1];
        const off_t chromaSize = lseek(chromaFd, 0, SEEK_END);
        if (chromaSize <= 0 || chromaBytes > static_cast<uint64_t>(chromaSize)) return false;
        chromaAt = 0;
    }
    s->mapLength[0] = static_cast<size_t>(lumaSize);
    s->map[0] = mmap(nullptr, s->mapLength[0], PROT_READ, MAP_SHARED, lumaFd, 0);
    if (s->map[0] == MAP_FAILED) {
        s->map[0] = nullptr;
        return false;
    }
    s->syncFd[0] = lumaFd;
    const uint8_t* chromaBase = static_cast<const uint8_t*>(s->map[0]);
    if (chromaFd != lumaFd) {
        s->mapLength[1] = static_cast<size_t>(lseek(chromaFd, 0, SEEK_END));
        s->map[1] = mmap(nullptr, s->mapLength[1], PROT_READ, MAP_SHARED, chromaFd, 0);
        if (s->map[1] == MAP_FAILED) {
            s->map[1] = nullptr;
            munmap(s->map[0], s->mapLength[0]);
            s->map[0] = nullptr;
            return false;
        }
        s->syncFd[1] = chromaFd;
        chromaBase = static_cast<const uint8_t*>(s->map[1]);
    }
    s->y = static_cast<const uint8_t*>(s->map[0]) + planes.lumaOffset;
    s->uv = chromaBase + chromaAt;
    s->yStride = planes.lumaStride;
    s->uvStride = planes.chromaStride;
    s->vuOrder = planes.vuOrder;
    s->width = width;
    s->height = height;
    return true;
}

void unmapAnchor(AnchorState* s) {
    for (int i = 0; i < 2; ++i) {
        if (s->map[i] != nullptr) munmap(s->map[i], s->mapLength[i]);
        s->map[i] = nullptr;
        s->syncFd[i] = -1;
    }
    s->y = s->uv = nullptr;
}
std::mutex gAnchorLock;
std::condition_variable gAnchorUnpinned;
std::unordered_map<const AHardwareBuffer*, AnchorState> gAnchorStates;
std::unordered_map<uint64_t, std::pair<AHardwareBuffer*, uint32_t>> gAnchorBySource;

bool anchorPinned(const AHardwareBuffer* buffer) {
    std::lock_guard lock(gAnchorLock);
    auto it = gAnchorStates.find(buffer);
    return it != gAnchorStates.end() && it->second.pins > 0;
}

// The anchor `buffer` carries `frame` for every core buffer of the request (lock_ of the session held).
void markAnchor(AHardwareBuffer* buffer, uint32_t frame, const std::vector<camera3_stream_buffer_t>& outputs,
                const camera3_stream_t* anchorStream) {
    std::lock_guard lock(gAnchorLock);
    AnchorState& state = gAnchorStates[buffer];
    state.frame = frame;
    state.ready = false;
    for (const auto& o : outputs) {
        if (o.stream == anchorStream || o.buffer == nullptr || *o.buffer == nullptr || (*o.buffer)->numFds < 1) continue;
        const uint64_t inode = inodeOf((*o.buffer)->data[0]);
        if (inode != 0) gAnchorBySource[inode] = {buffer, frame};
    }
}

// The anchor `buffer` of `frame` is filled (after its release fence) or failed.
void anchorBack(AHardwareBuffer* buffer, uint32_t frame, bool ok) {
    std::lock_guard lock(gAnchorLock);
    auto it = gAnchorStates.find(buffer);
    static int logged = 0;
    if (logged++ < 4)
        ALOGI("preview anchor of frame %u back: %s, %s", frame, ok ? "OK" : "error",
              it == gAnchorStates.end() ? "unknown buffer" : it->second.frame == frame ? "same frame" : "other frame");
    if (it != gAnchorStates.end() && it->second.frame == frame) it->second.ready = ok;
}

// The share of blown highlights (luma 250 and up) in the newest preview the ISP wrote (the anchor
// buffer of the latest frame back from the HAL), on every 8th row and column: our HDR scene check
// for the app's automatic HDR ("hdr ... yuv", 23/12/2026; the Xiaomi scene detector is not here).
// -1 when no anchor is ready.
// The share of blown highlights in the preview from which the automatic HDR takes an HDR burst.
constexpr double kHdrClippedShare = 0.02;

double anchorClippedShare() {
    const AHardwareBuffer* buffer = nullptr;
    AnchorState a;
    {
        std::lock_guard lock(gAnchorLock);
        auto newest = gAnchorStates.end();
        for (auto it = gAnchorStates.begin(); it != gAnchorStates.end(); ++it) {
            if (!it->second.ready || it->second.y == nullptr) continue;
            if (newest == gAnchorStates.end() || it->second.frame > newest->second.frame) newest = it;
        }
        if (newest == gAnchorStates.end()) return -1.0;
        buffer = newest->first;
        ++newest->second.pins;
        a = newest->second;
    }
    dma_buf_sync sync{DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
    if (a.syncFd[0] >= 0) ioctl(a.syncFd[0], DMA_BUF_IOCTL_SYNC, &sync);
    uint64_t clipped = 0, count = 0;
    for (uint32_t y = 0; y < a.height; y += 8) {
        const uint8_t* row = a.y + static_cast<size_t>(y) * a.yStride;
        for (uint32_t x = 0; x < a.width; x += 8) {
            clipped += row[x] >= 250;
            ++count;
        }
    }
    sync.flags = DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ;
    if (a.syncFd[0] >= 0) ioctl(a.syncFd[0], DMA_BUF_IOCTL_SYNC, &sync);
    {
        std::lock_guard lock(gAnchorLock);
        auto it = gAnchorStates.find(buffer);
        if (it != gAnchorStates.end()) --it->second.pins;
        gAnchorUnpinned.notify_all();
    }
    return count ? static_cast<double>(clipped) / count : -1.0;
}

// The session drops its anchor buffers: forget them, after any copy in progress.
void forgetAnchors(const std::vector<AHardwareBuffer*>& buffers) {
    std::unique_lock lock(gAnchorLock);
    for (AHardwareBuffer* b : buffers) {
        gAnchorUnpinned.wait_for(lock, std::chrono::milliseconds(200), [&] {
            auto it = gAnchorStates.find(b);
            return it == gAnchorStates.end() || it->second.pins == 0;
        });
        auto it = gAnchorStates.find(b);
        if (it != gAnchorStates.end()) unmapAnchor(&it->second);
        gAnchorStates.erase(b);
    }
    for (auto it = gAnchorBySource.begin(); it != gAnchorBySource.end();) {
        if (std::find(buffers.begin(), buffers.end(), it->second.first) != buffers.end())
            it = gAnchorBySource.erase(it);
        else
            ++it;
    }
}
// Xiaomi vendor operation mode of the 60 fps video session (the app's 0x8000 | fps). The core sends
// it straight to the HAL, mapped to NORMAL, with the frame rate only in the requests.
constexpr int32_t kXiaomiVideo60OperationMode = 0x803c;
constexpr uint64_t kUsageVideoEncoder = GRALLOC_USAGE_HW_VIDEO_ENCODER;

// The session parameters for the HAL: `params` plus recordingMaxFps when the configuration records
// above 30 fps (the session's AE target range, or the 60 fps operation mode). Null keeps `params`.
std::shared_ptr<MiMetadata> withRecordingFps(const StreamConfiguration& config, int cameraId) {
    bool recording = false;
    for (const Stream& s : config.streams) recording |= (static_cast<uint64_t>(s.usage) & kUsageVideoEncoder) != 0;
    if (!recording) return nullptr;
    const camera_metadata_t* params = settingsOf(config.sessionParams);
    int32_t fps = 0;
    camera_metadata_ro_entry_t e;
    if (params != nullptr && find_camera_metadata_ro_entry(params, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &e) == 0 &&
        e.count == 2) {
        fps = e.data.i32[1];
    }
    if (fps == 0 && config.operationMode == kXiaomiVideo60OperationMode) fps = 60;
    if (fps <= 30) return nullptr;
    if (params != nullptr && find_camera_metadata_ro_entry(params, kSamsungRecordingMaxFps, &e) == 0) return nullptr;
    camera_metadata_t* base = params != nullptr ? clone_camera_metadata(params) : allocate_camera_metadata(1, 8);
    if (base == nullptr) return nullptr;
    auto impl = Metadata::create(base);
    if (impl->update(kSamsungRecordingMaxFps, &fps, TYPE_INT32, 1) != 0) {
        ALOGW("camera %d: recordingMaxFps not accepted by the metadata", cameraId);
        return nullptr;
    }
    ALOGI("camera %d: recording at %d fps: recordingMaxFps %d in the session parameters", cameraId, fps, fps);
    return std::make_shared<MiMetadata>(impl);
}

// The settings to keep after `sent` reached the HAL: the one-shot entries go back to their
// steady value (AF and precapture triggers to IDLE, a STILL_CAPTURE intent to `steadyIntent`).
// Null when `sent` has none to reset.
std::shared_ptr<MiMetadata> withoutOneShots(const camera_metadata_t* sent, uint8_t steadyIntent) {
    camera_metadata_ro_entry_t e;
    const bool af = find_camera_metadata_ro_entry(sent, ANDROID_CONTROL_AF_TRIGGER, &e) == 0 && e.count == 1 &&
                    e.data.u8[0] != ANDROID_CONTROL_AF_TRIGGER_IDLE;
    const bool ae = find_camera_metadata_ro_entry(sent, ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, &e) == 0 &&
                    e.count == 1 && e.data.u8[0] != ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_IDLE;
    const bool still = find_camera_metadata_ro_entry(sent, ANDROID_CONTROL_CAPTURE_INTENT, &e) == 0 &&
                       e.count == 1 && e.data.u8[0] == ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE;
    if (!af && !ae && !still) return nullptr;
    auto impl = Metadata::create(clone_camera_metadata(sent));
    uint8_t idle = 0;
    if (af) impl->update(ANDROID_CONTROL_AF_TRIGGER, &idle, TYPE_BYTE, 1);
    if (ae) impl->update(ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER, &idle, TYPE_BYTE, 1);
    if (still) impl->update(ANDROID_CONTROL_CAPTURE_INTENT, &steadyIntent, TYPE_BYTE, 1);
    return std::make_shared<MiMetadata>(impl);
}

// The settings of a seamless zoom camera (config "fusion") for the Samsung HAL, from the complete
// settings the app and the core sent; null when there is nothing to change. *zoom gets the
// requested zoom.
// - Zoom: the app zooms through the crop region (and android.control.zoomRatio, 1 unless it sets
//   one), up to the announced fusionAppMax. The Samsung camera picks its lens from
//   samsung.android.scaler.zoomRatio and crops in the ISP from the crop region up to 8x
//   (m_updateCropRegion "maxZoom(8000)"), so it gets the requested ratio in its tag and in
//   zoomRatio (as the session probe sent them, 08/12/2026), and the crop region capped at
//   fusionHalMax around the app's center; our fusion plugin crops the rest
//   (hyos_micam_fusion_zoom).
// - Frame rate: with two sensors running, PIPE_SYNC drops a frame whenever AE lets one fall below
//   the other (25 fps: 1 frame in 6 went out as a buffer error, 08/12/2026), so the AE target range
//   is fixed at its maximum.
std::shared_ptr<MiMetadata> fusionSettings(const camera_metadata_t* s, const SessionOptions& o, float* zoom) {
    *zoom = 0.0f;
    if (s == nullptr || o.fusionHalMax <= 0.0f || o.activeWidth <= 0 || o.activeHeight <= 0) return nullptr;
    camera_metadata_ro_entry_t e;
    float ratio = 1.0f;
    if (find_camera_metadata_ro_entry(s, ANDROID_CONTROL_ZOOM_RATIO, &e) == 0 && e.count == 1 && e.data.f[0] > 0.0f) {
        ratio = e.data.f[0];
    }
    float cx = o.activeWidth / 2.0f, cy = o.activeHeight / 2.0f;
    if (find_camera_metadata_ro_entry(s, ANDROID_SCALER_CROP_REGION, &e) == 0 && e.count >= 4 && e.data.i32[2] > 0 &&
        e.data.i32[3] > 0) {
        // The smaller of the two ratios: a 16:9 crop of the 4:3 array at 1x is full width.
        ratio *= std::min(static_cast<float>(o.activeWidth) / e.data.i32[2],
                          static_cast<float>(o.activeHeight) / e.data.i32[3]);
        cx = e.data.i32[0] + e.data.i32[2] / 2.0f;
        cy = e.data.i32[1] + e.data.i32[3] / 2.0f;
    }
    ratio = std::clamp(ratio, 1.0f, o.fusionAppMax);
    const float halRatio = std::min(ratio, o.fusionHalMax);
    const int32_t w = static_cast<int32_t>(o.activeWidth / halRatio) & ~1;
    const int32_t h = static_cast<int32_t>(o.activeHeight / halRatio) & ~1;
    const int32_t x = std::clamp(static_cast<int32_t>(cx - w / 2.0f), 0, o.activeWidth - w) & ~1;
    const int32_t y = std::clamp(static_cast<int32_t>(cy - h / 2.0f), 0, o.activeHeight - h) & ~1;
    const int32_t crop[4] = {x, y, w, h};
    Metadata own(clone_camera_metadata(s));
    own.update(ANDROID_SCALER_CROP_REGION, const_cast<int32_t*>(crop), TYPE_INT32, 4);
    own.update(ANDROID_CONTROL_ZOOM_RATIO, &ratio, TYPE_FLOAT, 1);
    own.update(kSamsungZoomRatio, &ratio, TYPE_FLOAT, 1);
    if (find_camera_metadata_ro_entry(s, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &e) == 0 && e.count == 2 &&
        e.data.i32[0] < e.data.i32[1]) {
        const int32_t fixed[2] = {e.data.i32[1], e.data.i32[1]};
        own.update(ANDROID_CONTROL_AE_TARGET_FPS_RANGE, const_cast<int32_t*>(fixed), TYPE_INT32, 2);
    }
    *zoom = ratio;
    return std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
}

// "min-max" of android.control.aeTargetFpsRange, for the log.
std::string fpsRange(const camera_metadata_t* meta) {
    camera_metadata_ro_entry_t e;
    if (meta == nullptr ||
        find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AE_TARGET_FPS_RANGE, &e) != 0 ||
        e.count < 2) {
        return "none";
    }
    return std::to_string(e.data.i32[0]) + "-" + std::to_string(e.data.i32[1]);
}

// A copy of a result with android.logicalMultiCamera.activePhysicalId set to the camera id when
// the HAL left it out. The MIVI policy takes the master camera of a capture from that key of the
// vendor results (DeviceSessionPolicy::updateFlashStatus, atoi of the string); the MediaTek HAL
// sends it in every result, the Samsung HAL (no logical multi-camera) never. Without it the
// master id stayed -1: the ZSL capture asked camera -1 and found no frame metadata, and the
// capture hung (05/12/2026).
// android.control.afMode is also added (the last one sent to the HAL) to a result that carries
// afState without it: the Samsung HAL sends afState in a partial result, and the HyperOS camera
// app reads afMode from the same partial result without a null check once a touch focus is
// running (MiCamera2 processAfResult; 06/12/2026: NullPointerException on Integer.intValue in
// onCaptureProgressed, the app crashed on every tap to focus).
template <typename T>
void append(std::vector<uint8_t>& data, T value) {
    const auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    data.insert(data.end(), bytes, bytes + sizeof(value));
}

// One element of a metadata entry as a number.
double elementOf(const camera_metadata_ro_entry_t& e, size_t i) {
    switch (e.type) {
        case TYPE_BYTE: return e.data.u8[i];
        case TYPE_INT32: return e.data.i32[i];
        case TYPE_FLOAT: return e.data.f[i];
        case TYPE_INT64: return static_cast<double>(e.data.i64[i]);
        case TYPE_DOUBLE: return e.data.d[i];
        case TYPE_RATIONAL:
            return e.data.r[i].denominator != 0
                           ? static_cast<double>(e.data.r[i].numerator) / e.data.r[i].denominator
                           : 0.0;
        default: return 0.0;
    }
}

// The config "result" values and "derive" entries (docs/micam-raw-plugins.md), put in the frame
// result: the one carrying android.sensor.exposureTime, where the RAW plugins read the frame's
// black level, gains and sensor data. Derived entries are computed from the HAL's own result.
void addResultValues(Metadata& own, const camera_metadata_t* meta,
                     const std::vector<SessionOptions::ResultValue>& values,
                     const std::vector<SessionOptions::ResultDerive>& derives) {
    for (const auto& v : values) {
        own.update(v.tag, const_cast<uint8_t*>(v.data.data()), v.type, v.count);
    }
    for (const auto& d : derives) {
        camera_metadata_ro_entry_t e;
        if (find_camera_metadata_ro_entry(meta, d.source, &e) != 0 || e.count == 0) continue;
        std::vector<uint8_t> data;
        for (size_t i = 0; i < e.count; ++i) {
            const double x = elementOf(e, i) * d.factor;
            switch (d.type) {
                case TYPE_BYTE: data.push_back(static_cast<uint8_t>(std::llround(x))); break;
                case TYPE_INT32: append(data, static_cast<int32_t>(std::llround(x))); break;
                case TYPE_FLOAT: append(data, static_cast<float>(x)); break;
                case TYPE_INT64: append(data, static_cast<int64_t>(std::llround(x))); break;
                case TYPE_DOUBLE: append(data, x); break;
                case TYPE_RATIONAL: {
                    // Fixed denominator: the rodin ArcSoft super night reads its colour matrix
                    // (0x910000ba) as num/den pairs.
                    constexpr int32_t kDen = 1 << 16;
                    append(data, camera_metadata_rational_t{static_cast<int32_t>(std::llround(x * kDen)), kDen});
                    break;
                }
                default: return;
            }
        }
        own.update(d.tag, data.data(), d.type, e.count);
    }
}

// Config "night": what the Xiaomi scene detector (misd) of a Xiaomi HAL publishes for a dark scene,
// derived from the Samsung AE. The HyperOS app (w2.C0, ma.e, ma.r) reads, from the frame results:
//   xiaomi.ai.misd.NonSemanticScene: int32 pairs {scene, value}; scene 3 is night, value >> 8 the
//       trigger mode (1 = super night on);
//   xiaomi.ai.misd.SuperNightCaptureExpTime: int32 count, then count pairs {mode, capture ms}; the
//       app takes the pair of the trigger mode. Without it there is no night state at all.
// and, for the MIVI policy (DeviceSessionPolicyImpl::updateSuperNightStatus copies it into the
// SuperNightData the super night photographer is built from; the app also forwards it, ma.E):
//   xiaomi.supernight.checker: 72 bytes of int32: the burst length (the photographer makes one
//       request per frame and aborts with "frameCount is 0" without it), ev[8], 8 unused words and,
//       at byte 68, the burst exposure sum in ms. Zero frames while the scene is bright.
// Brightness = exposure ms × ISO / 100 × post-RAW boost / 100; dark from `enter`, bright again
// below half of it (no flicker at the edge).
void addNightResult(Metadata& own, const camera_metadata_t* meta, int cameraId,
                    const SessionOptions::Night& night) {
    camera_metadata_ro_entry_t e;
    if (find_camera_metadata_ro_entry(meta, ANDROID_SENSOR_EXPOSURE_TIME, &e) != 0 || e.count == 0) return;
    const double exposureMs = static_cast<double>(e.data.i64[0]) / 1e6;
    const int64_t exposureNs = static_cast<int64_t>(exposureMs * 1e6);
    if (find_camera_metadata_ro_entry(meta, ANDROID_SENSOR_SENSITIVITY, &e) != 0 || e.count == 0) return;
    const int32_t iso = e.data.i32[0];
    double level = exposureMs * iso / 100.0;
    // The base of the burst's manual exposure ("nightexp"): frames the AE exposed itself only (the
    // burst frames report AE off and must not raise it frame after frame).
    camera_metadata_ro_entry_t ae;
    const bool manual = find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AE_MODE, &ae) == 0 && ae.count > 0 &&
                        ae.data.u8[0] == ANDROID_CONTROL_AE_MODE_OFF;
    if (!manual && night.autoExposureNs && night.autoIso) {
        night.autoExposureNs->store(exposureNs, std::memory_order_relaxed);
        night.autoIso->store(iso, std::memory_order_relaxed);
    }
    if (find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_POST_RAW_SENSITIVITY_BOOST, &e) == 0 &&
        e.count > 0 && e.data.i32[0] > 0) {
        level *= e.data.i32[0] / 100.0;
    }
    bool dark = night.dark->load();
    if (!dark && level >= night.enter) {
        dark = true;
    } else if (dark && level < night.enter / 2.0) {
        dark = false;
    }
    if (night.dark->exchange(dark) != dark) {
        ALOGI("camera %d: night scene %s (exposure %.1f ms, level %.0f)", cameraId, dark ? "on" : "off",
              exposureMs, level);
    }
    // "nightexp ... yuv": the state stays ours (the YUV photo burst gets the long exposure); the app
    // sees a normal scene, so it never asks for the RAW super night.
    if (night.yuv) dark = false;
    std::vector<uint8_t> scene;
    append(scene, int32_t{3});
    append(scene, static_cast<int32_t>(dark ? 1 << 8 : 0));
    own.update(night.sceneTag, scene.data(), TYPE_BYTE, scene.size());
    if (dark) {
        std::vector<uint8_t> plan;
        append(plan, int32_t{1});
        append(plan, int32_t{1});
        append(plan, night.captureMs);
        own.update(night.expTimeTag, plan.data(), TYPE_BYTE, plan.size());
    }
    if (night.checkerTag != 0) {
        std::vector<uint8_t> checker;
        append(checker, static_cast<int32_t>(dark ? night.frames : 0));
        for (int32_t ev : night.ev) append(checker, dark ? ev : int32_t{0});
        for (int i = 0; i < 8; ++i) append(checker, int32_t{0});
        append(checker, static_cast<int32_t>(dark ? exposureMs * night.frames + 0.5 : 0));
        own.update(night.checkerTag, checker.data(), TYPE_BYTE, checker.size());
    }
}

// Config "hdr": what the MediaTek HAL's HDR checker publishes for the MIVI policy, which only takes a
// RAW HDR shot when the frame results report an HDR scene (DeviceSessionPolicyImpl::canDoHdr: "hdr
// checker didn't detect hdr scenes" otherwise; updateHdrStatus, rodin libmicamera_hal_policy.so):
//   xiaomi.hdr.hdrDetected: byte, 1 = HDR scene;
//   xiaomi.hdr.hdrChecker: 56 bytes of int32, copied whole: the burst length at byte 8, the per-frame
//       EVs from byte 12 (6), the scene type at byte 52. RawHdrPhotographer wants 6 frames and a
//       negative fourth EV, or resets the list to its own {0, 0, 0, -32, -16, 0}.
// Reported while the app's HDR is on (mode 2); auto (1) needs a scene detector of our own (pending),
// and a dark scene stays with the super night.
void addHdrResult(Metadata& own, const SessionOptions::Hdr& hdr, bool dark) {
    // "hdr ... yuv": the app never hears of an HDR scene (no RAW HDR burst); the adapter handles it.
    const bool on = !hdr.yuv && !dark && hdr.mode && hdr.mode->load(std::memory_order_relaxed) == 2;
    uint8_t detected = on ? 1 : 0;
    own.update(hdr.detectedTag, &detected, TYPE_BYTE, 1);
    std::vector<uint8_t> checker;
    append(checker, int32_t{0});
    append(checker, int32_t{0});
    append(checker, static_cast<int32_t>(on ? hdr.frames : 0));
    for (int32_t ev : hdr.ev) append(checker, on ? ev : int32_t{0});
    for (int i = 0; i < 4; ++i) append(checker, int32_t{0});
    append(checker, int32_t{0});  // scene type
    own.update(hdr.checkerTag, checker.data(), TYPE_BYTE, checker.size());
}

// hdrGain: the light the frame lacks when it is a YUV HDR burst frame ("hdr ... yuv"), 0 otherwise; put
// into its result carrying android.sensor.exposureTime as xiaomi.hyos990.hdrGain.
std::shared_ptr<MiMetadata> resultCopy(const camera_metadata_t* meta, int cameraId, int afMode,
                                       const SessionOptions& options, std::atomic<int>* lastPhysical,
                                       float hdrGain = 0.0f) {
    if (meta == nullptr) return std::make_shared<MiMetadata>(Metadata::create(nullptr));
    camera_metadata_ro_entry_t e;
    // A logical camera: the physical camera the HAL names in this result picks the entries. The
    // Samsung HAL leaves android.logicalMultiCamera.activePhysicalId out and names the sensor of
    // the frame in samsung.android.control.runningPhysicalId ("0" wide, "52" tele, in the same
    // partial result as android.sensor.exposureTime; 08/12/2026).
    const std::vector<SessionOptions::ResultValue>* values = &options.resultValues;
    const std::vector<SessionOptions::ResultDerive>* derives = &options.resultDerives;
    if (!options.physicalResults.empty() &&
        ((find_camera_metadata_ro_entry(meta, ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, &e) == 0 &&
          e.count > 1) ||
         (find_camera_metadata_ro_entry(meta, kSamsungRunningPhysicalId, &e) == 0 && e.count > 1))) {
        const int physical = atoi(std::string(reinterpret_cast<const char*>(e.data.u8), strnlen(
                reinterpret_cast<const char*>(e.data.u8), e.count)).c_str());
        auto found = options.physicalResults.find(physical);
        if (found != options.physicalResults.end()) {
            values = &found->second.values;
            derives = &found->second.derives;
        }
        if (lastPhysical != nullptr && lastPhysical->exchange(physical) != physical) {
            ALOGI("camera %d: active physical camera %d%s", cameraId, physical,
                  found != options.physicalResults.end() ? " (its own result values)" : "");
        }
    }
    const bool night = options.night.sceneTag != 0 && options.night.dark != nullptr;
    const bool hdr = options.hdr.statusTag != 0 && options.hdr.mode != nullptr;
    const bool frameResult = (!values->empty() || !derives->empty() || night || hdr || hdrGain > 0.0f) &&
                             find_camera_metadata_ro_entry(meta, ANDROID_SENSOR_EXPOSURE_TIME, &e) == 0;
    // A Samsung logical camera (seamless zoom 20) may name its own physical sensor here, a Samsung
    // id the core does not know (or one of our other cameras): it is replaced too.
    const std::string own_id = std::to_string(cameraId);
    const bool hasId = find_camera_metadata_ro_entry(meta, ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, &e) == 0 &&
                       e.count == own_id.size() + 1 && memcmp(e.data.u8, own_id.c_str(), e.count) == 0;
    const bool needAfMode = afMode >= 0 && find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AF_STATE, &e) == 0 &&
                            find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AF_MODE, &e) != 0;
    if (hasId && !needAfMode && !frameResult) {
        return std::make_shared<MiMetadata>(Metadata::create(clone_camera_metadata(meta)));
    }
    Metadata own(clone_camera_metadata(meta));
    if (frameResult) addResultValues(own, meta, *values, *derives);
    if (frameResult && night) addNightResult(own, meta, cameraId, options.night);
    if (frameResult && hdr) addHdrResult(own, options.hdr, night && options.night.dark->load());
    if (frameResult && hdrGain > 0.0f && options.hdr.gainTag != 0) own.update(options.hdr.gainTag, &hdrGain, TYPE_FLOAT, 1);
    if (!hasId) {
        own.update(ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, const_cast<char*>(own_id.c_str()), TYPE_BYTE,
                   own_id.size() + 1);
    }
    if (needAfMode) {
        uint8_t mode = static_cast<uint8_t>(afMode);
        own.update(ANDROID_CONTROL_AF_MODE, &mode, TYPE_BYTE, 1);
    }
    return std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
}

std::shared_ptr<MiMetadata> wrapCopy(const camera_metadata_t* meta) {
    camera_metadata_t* copy = meta != nullptr ? clone_camera_metadata(meta) : nullptr;
    return std::make_shared<MiMetadata>(Metadata::create(copy));
}

// Waits for and closes a HAL release fence.
void consumeFence(int fd) {
    if (fd < 0) return;
    struct pollfd p = {.fd = fd, .events = POLLIN, .revents = 0};
    int r;
    do {
        r = poll(&p, 1, kFenceTimeoutMs);
    } while (r < 0 && errno == EINTR);
    if (r <= 0) ALOGW("release fence %d not signalled (%d)", fd, r);
    close(fd);
}

int dupFence(int fd) {
    return fd >= 0 ? dup(fd) : -1;
}

struct StreamEntry {
    camera3_stream_t stream = {};
    std::string physical;
    int32_t id = 0;
    int32_t dataSpace = 0;    // as requested by the framework
    int32_t coreFormat = 0;   // as requested by the framework (stream.format is what the HAL gets)
    bool configured = false;  // known to the HAL (part of a configuration that succeeded)
    // Never swapped to NV12, STILL_CAPTURE frames included: the YUV ZSL streams of a portrait
    // session, whose photo takes its frames from the ZSL queue that the preview requests fill, so
    // the photo would mix swapped and unswapped frames. Our capbokeh swaps its one input instead
    // (see stillChroma).
    bool keepNv21 = false;
};

// The format the Samsung HAL gets for a stream. It refuses NV21 (17) output streams with CPU usage
// ("Not supported image format(0x11) usage(0x20033)", 11/12/2026): the portrait realtime streams
// of the MIVI core are NV21 so that the core's preview and photo lookups tell them apart
// (docs/micam-portrait.md), and the HAL gets them as YCbCr_420_888, which it fills as NV21 anyway.
int32_t halFormat(const Stream& s) {
    constexpr uint64_t kCpu = AHARDWAREBUFFER_USAGE_CPU_READ_MASK | AHARDWAREBUFFER_USAGE_CPU_WRITE_MASK;
    if (s.streamType == CAMERA3_STREAM_OUTPUT && s.format == HAL_PIXEL_FORMAT_YCrCb_420_SP &&
        (static_cast<uint64_t>(s.usage) & kCpu) != 0) {
        return HAL_PIXEL_FORMAT_YCbCr_420_888;
    }
    return s.format;
}

// One buffer handed to the HAL: what the framework sent, returned as it came (core data
// included) with the status filled in.
struct InFlight {
    StreamBuffer original;
    buffer_handle_t owned = nullptr;  // per-request import (buffer id 0), freed on return
    bool companion = false;  // added by the adapter (companionBuffers), goes back to the core
    bool still = false;  // output of a STILL_CAPTURE request: delivered as NV12 (swapChroma)
};

class Session;

struct Callbacks : camera3_callback_ops_t {
    Session* session;
};

class Session final : public IMicamDeviceSession {
public:
    Session(camera3_device_t* device, const SessionOptions& options, std::shared_ptr<IMicamDeviceCallback> callback)
        : device_(device),
          options_(options),
          id_(options.frameworkId),
          halParams_(options.halParams),
          callback_(std::move(callback)) {
        ops_.process_capture_result = onResult;
        ops_.notify = onNotify;
        ops_.request_stream_buffers = onRequestBuffers;
        ops_.return_stream_buffers = onReturnBuffers;
        ops_.session = this;
    }

    ~Session() override { closeDevice(); }

    int initialize() { return device_->ops->initialize(device_, &ops_); }

    int constructDefaultRequestSettings(RequestTemplate type,
                                        std::shared_ptr<MiMetadata>& settings) override {
        settings.reset();
        if (!open()) return CAMERA_DISCONNECTED;
        const camera_metadata_t* meta = device_->ops->construct_default_request_settings(
                device_, static_cast<int>(type));
        if (meta == nullptr) {
            ALOGW("camera %d: no default settings for template %d", id_, static_cast<int>(type));
            return ILLEGAL_ARGUMENT;
        }
        settings = wrapCopy(meta);
        return OK;
    }

    int configureStreams(const StreamConfiguration& config, HalStreamConfiguration& halConfig) override {
        halConfig.streams.clear();
        if (!open()) return CAMERA_DISCONNECTED;
        std::lock_guard configure(configureLock_);
        std::vector<camera3_stream_t*> streams;
        std::map<int32_t, std::unique_ptr<StreamEntry>> next;
        {
            std::lock_guard lock(lock_);
            for (const Stream& s : config.streams) {
                if (next.count(s.id) != 0) {
                    ALOGE("camera %d: stream %d listed twice", id_, s.id);
                    putBack(next);
                    return ILLEGAL_ARGUMENT;
                }
                auto it = streams_.find(s.id);
                std::unique_ptr<StreamEntry> entry;
                if (it != streams_.end()) {
                    entry = std::move(it->second);
                    streams_.erase(it);
                    const camera3_stream_t& old = entry->stream;
                    if (old.stream_type != s.streamType || old.width != s.width ||
                        old.height != s.height || entry->coreFormat != s.format) {
                        ALOGE("camera %d: stream %d changed size or format", id_, s.id);
                        streams_[s.id] = std::move(entry);
                        putBack(next);
                        return ILLEGAL_ARGUMENT;
                    }
                } else {
                    entry = std::make_unique<StreamEntry>();
                    entry->id = s.id;
                    entry->stream.stream_type = s.streamType;
                    entry->stream.width = s.width;
                    entry->stream.height = s.height;
                    entry->coreFormat = s.format;
                    entry->stream.format = halFormat(s);
                    if (entry->stream.format != s.format) {
                        ALOGI("camera %d: stream %d format 0x%x goes to the HAL as 0x%x", id_, s.id, s.format,
                              entry->stream.format);
                    }
                }
                entry->dataSpace = s.dataSpace;
                entry->physical = physicalId(s.physicalCameraId);
                entry->stream.usage = s.usage;
                entry->stream.data_space = toLegacyDataspace(s.dataSpace);
                entry->stream.rotation = s.rotation;
                entry->stream.physical_camera_id = entry->physical.c_str();
                streams.push_back(&entry->stream);
                next.emplace(s.id, std::move(entry));
            }
        }
        // The seamless zoom camera fills one YUV stream next to its preview: a second one got no
        // frame at all (08/12/2026, session probe --yuv 2: 89 and 0 buffers back), and the MIVI
        // photo mode configures two 4032x3024 YUV streams. Further YUV streams of the first one's
        // size stay out of the HAL configuration, and their buffers get a copy of its frame.
        int32_t primary = -1;
        std::set<int32_t> mirrors;
        if (options_.fusionHalMax > 0.0f) {
            const Stream* first = nullptr;
            for (const Stream& s : config.streams) {
                if (s.streamType != CAMERA3_STREAM_OUTPUT || s.format != HAL_PIXEL_FORMAT_YCbCr_420_888) continue;
                if (first == nullptr) {
                    first = &s;
                } else if (s.width == first->width && s.height == first->height) {
                    mirrors.insert(s.id);
                }
            }
            if (!mirrors.empty()) {
                primary = first->id;
                std::lock_guard lock(lock_);
                for (int32_t id : mirrors) {
                    const camera3_stream_t* p = &next.at(id)->stream;
                    streams.erase(std::remove(streams.begin(), streams.end(), p), streams.end());
                }
            }
        }
        const bool anchored = addAnchor(config, streams);
        camera3_stream_configuration_t hal = {};
        hal.num_streams = static_cast<uint32_t>(streams.size());
        hal.streams = streams.data();
        hal.operation_mode = toHalOperationMode(config.operationMode);
        const std::shared_ptr<MiMetadata> sessionParams = withRecordingFps(config, id_);
        hal.session_parameters = sessionParams ? settingsOf(sessionParams) : settingsOf(config.sessionParams);
        // Test switch (23/12/2026, the ISP multi-frame still): /data/vendor/camera/hyos_params_first also sends a
        // set_parameters string before the configuration, where the HAL decides its capture TNR
        // (m_checkCaptureTNR reads samsungcamera and the shooting mode): the file's first line, or the
        // configured string when it is empty.
        if (FILE* f = fopen("/data/vendor/camera/hyos_params_first", "re")) {
            char line[256] = {};
            const bool own = fgets(line, sizeof(line), f) != nullptr;
            fclose(f);
            std::string first = own ? std::string(line) : std::string();
            while (!first.empty() && (first.back() == '\n' || first.back() == '\r' || first.back() == ' ')) first.pop_back();
            setHalParameters(first.empty() ? halParams_ : first);
        }
        int err = device_->ops->configure_streams(device_, &hal);
        if (err == 0) setHalParameters(halParams_);
        std::lock_guard lock(lock_);
        if (err != 0) {
            ALOGE("camera %d: configure_streams (%u streams, mode 0x%x): %d", id_, hal.num_streams,
                  hal.operation_mode, err);
            putBack(next);
            return toStatus(err);
        }
        setAnchorBuffers(anchored);  // lock_ held
        // Streams left out of the new configuration are gone: drop their buffers.
        for (auto& [id, entry] : streams_) dropStreamBuffers(id);
        streams_ = std::move(next);
        for (auto& [id, entry] : streams_) entry->configured = true;
        // A portrait session declares its realtime streams NV21 (docs/micam-portrait.md); its
        // YCbCr_420_888 streams are then the ZSL ones the photo reads.
        bool portrait = false;
        for (auto& [id, entry] : streams_) portrait |= entry->coreFormat == HAL_PIXEL_FORMAT_YCrCb_420_SP;
        for (auto& [id, entry] : streams_) {
            entry->keepNv21 = portrait && entry->stream.stream_type == CAMERA3_STREAM_OUTPUT &&
                              entry->coreFormat == HAL_PIXEL_FORMAT_YCbCr_420_888;
            if (entry->keepNv21) ALOGI("camera %d: stream %d: frames kept NV21 (portrait)", id_, id);
        }
        primaryYuv_ = primary;
        mirrors_ = mirrors;
        mirrorFrames_.clear();
        for (int32_t id : mirrors) {
            camera3_stream_t& m = streams_.at(id)->stream;
            const camera3_stream_t& p = streams_.at(primary)->stream;
            m.usage = p.usage;
            m.max_buffers = p.max_buffers;
            ALOGI("camera %d: stream %d is a copy of stream %d (one YUV stream per HAL configuration)", id_, id,
                  primary);
        }
        for (const Stream& s : config.streams) {
            const StreamEntry& e = *streams_.at(s.id);
            HalStream h = {};
            h.id = s.id;
            h.overrideFormat = e.coreFormat;
            if (e.stream.stream_type == CAMERA3_STREAM_INPUT) {
                h.consumerUsage = e.stream.usage;
            } else {
                h.producerUsage = e.stream.usage;
            }
            h.maxBuffers = static_cast<int32_t>(e.stream.max_buffers);
            h.overrideDataSpace = e.dataSpace;
            h.physicalCameraId = s.physicalCameraId;
            h.supportOffline = false;
            halConfig.streams.push_back(h);
            ALOGI("camera %d: stream %d type %d %ux%u format 0x%x usage 0x%llx max %u", id_, s.id,
                  e.stream.stream_type, e.stream.width, e.stream.height, e.stream.format,
                  static_cast<unsigned long long>(e.stream.usage), e.stream.max_buffers);
        }
        state_.reset();  // lock_ held
        resend_ = false;
        steadyIntent_ = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;
        ALOGI("camera %d: %zu streams configured (mode 0x%x -> 0x%x)", id_, halConfig.streams.size(),
              config.operationMode, hal.operation_mode);
        return OK;
    }

    int processCaptureRequest(const std::vector<CaptureRequest>& requests,
                              const std::vector<BufferCache>& cachesToRemove,
                              uint32_t& numRequestProcessed) override {
        numRequestProcessed = 0;
        if (!open()) return CAMERA_DISCONNECTED;
        removeCaches(cachesToRemove);
        for (const CaptureRequest& request : requests) {
            int status = processOne(request);
            if (status != OK) return status;
            ++numRequestProcessed;
        }
        return OK;
    }

    int flush() override {
        if (!open()) return CAMERA_DISCONNECTED;
        const int status = device_->ops->flush != nullptr ? toStatus(device_->ops->flush(device_)) : OK;
        // The HAL returned all its buffers: a mirror still waiting has no primary to come.
        returnPendingMirrors("flush");
        return status;
    }

    int close() override {
        closeDevice();
        return OK;
    }

    int signalStreamFlush(const std::vector<int>& streamIds, uint32_t) override {
        if (!open() || device_->common.version < CAMERA_DEVICE_API_VERSION_3_6 ||
            device_->ops->signal_stream_flush == nullptr) {
            return OK;
        }
        std::vector<const camera3_stream_t*> streams;
        {
            std::lock_guard lock(lock_);
            for (int id : streamIds) {
                auto it = streams_.find(id);
                if (it != streams_.end()) streams.push_back(&it->second->stream);
            }
        }
        device_->ops->signal_stream_flush(device_, static_cast<uint32_t>(streams.size()),
                                          streams.data());
        return OK;
    }

    int isReconfigurationRequired(const std::shared_ptr<MiMetadata>& oldParams,
                                  const std::shared_ptr<MiMetadata>& newParams,
                                  bool& required) override {
        required = true;
        if (!open() || device_->common.version < CAMERA_DEVICE_API_VERSION_3_6 ||
            device_->ops->is_reconfiguration_required == nullptr) {
            return OK;
        }
        int err = device_->ops->is_reconfiguration_required(device_, settingsOf(oldParams),
                                                             settingsOf(newParams));
        if (err == 0) required = false;
        return OK;
    }

    int switchToOffline(const std::vector<int>&, CameraOfflineSessionInfo&,
                        std::shared_ptr<IMicamOfflineSession>& session) override {
        session.reset();
        return OPERATION_NOT_SUPPORTED;
    }

    int repeatingRequestEnd(int, const std::vector<int>&) override { return OK; }

private:
    bool open() {
        std::lock_guard lock(lock_);
        return device_ != nullptr && !closed_;
    }

    void closeDevice() {
        camera3_device_t* device;
        {
            std::lock_guard lock(lock_);
            if (closed_) return;
            closed_ = true;
            device = device_;
        }
        returned_.notify_all();  // a request waiting for a buffer stops
        anchorFreed_.notify_all();  // and one waiting for an anchor buffer
        if (device != nullptr) {
            int err = device->common.close(&device->common);
            ALOGI("camera %d: closed (%d)", id_, err);
        }
        // The HAL delivered its last results while it closed: mirrors still waiting go back to the core.
        returnPendingMirrors("close");
        // Buffers the HAL never gave back (it closed with them, 23/12/2026: 1 to 3 after a photo) go back to
        // the core too, through returnStreamBuffers; only freed here, the core counted them at the HAL for
        // ever and kept their 4032x3024 buffers after the session.
        std::vector<StreamBuffer> stranded;
        {
            std::lock_guard lock(lock_);
            for (auto& [handle, inflight] : inflight_) {
                StreamBuffer sb = inflight->original;
                sb.status = CAMERA3_BUFFER_STATUS_OK;
                sb.acquireFence = -1;
                sb.releaseFence = -1;
                stranded.push_back(std::move(sb));
                freeBuffer(inflight->owned);
            }
            inflight_.clear();
            companionFrames_.clear();
        }
        if (!stranded.empty()) {
            ALOGW("camera %d: %zu buffer(s) still at the HAL after the close, returned to the core", id_, stranded.size());
            callback_->returnStreamBuffers(stranded);
            bufferReturned();
        }
        std::lock_guard lock(lock_);
        for (auto& [key, cached] : cache_) freeBuffer(cached.imported);
        cache_.clear();
        for (auto& [frame, list] : mirrorFrames_) {
            for (auto& m : list) {
                if (m.acquire_fence >= 0) ::close(m.acquire_fence);
            }
        }
        mirrorFrames_.clear();
        setAnchorBuffers(false);
    }

    // The Samsung seamless zoom camera (config "fusion") configures only with a display preview
    // stream next to the others (IMPLEMENTATION_DEFINED, GPU texture or composer usage): it sizes
    // its dual pipeline from it ("dual reference size"). The MIVI core asks for YUV streams only
    // (two 4032x3024 in the photo mode), and the HAL refused them (08/12/2026: getSize "Invalid
    // outputPortId(-1)", configure_streams -22). The adapter adds such a stream, the anchor, with
    // buffers of its own in every request; the core never sees it. 1440x1080 for 4:3 outputs,
    // 1920x1080 otherwise. Returns true when it was added to `streams`.
    bool addAnchor(const StreamConfiguration& config, std::vector<camera3_stream_t*>& streams) {
        if (options_.fusionHalMax <= 0.0f) return false;
        uint32_t width = 0, height = 0;
        for (const Stream& s : config.streams) {
            if (s.streamType != CAMERA3_STREAM_OUTPUT) continue;
            const uint64_t display = GRALLOC_USAGE_HW_TEXTURE | GRALLOC_USAGE_HW_COMPOSER;
            if (s.format == HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED && (static_cast<uint64_t>(s.usage) & display) != 0) {
                return false;  // the configuration has a preview stream of its own
            }
            if (static_cast<uint64_t>(s.width) * s.height > static_cast<uint64_t>(width) * height) {
                width = s.width;
                height = s.height;
            }
        }
        const bool fourThirds = width != 0 && width * 3 == height * 4;
        const uint32_t w = fourThirds ? 1440 : 1920, h = 1080;
        if (!anchor_ || anchor_->width != w || anchor_->height != h) {
            anchor_ = std::make_unique<camera3_stream_t>();
            anchor_->stream_type = CAMERA3_STREAM_OUTPUT;
            anchor_->width = w;
            anchor_->height = h;
            anchor_->format = HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED;
            anchor_->physical_camera_id = "";
        }
        anchor_->usage = GRALLOC_USAGE_HW_TEXTURE | GRALLOC_USAGE_HW_COMPOSER;
        anchor_->data_space = HAL_DATASPACE_UNKNOWN;
        anchor_->rotation = CAMERA3_STREAM_ROTATION_0;
        streams.push_back(anchor_.get());
        return true;
    }

    // After a configuration (lock_ held): the anchor's buffers for its new max_buffers, or none.
    void setAnchorBuffers(bool anchored) {
        forgetAnchors(anchorBuffers_);
        for (buffer_handle_t h : anchorHandles_) freeBuffer(h);
        for (AHardwareBuffer* b : anchorBuffers_) AHardwareBuffer_release(b);
        anchorHandles_.clear();
        anchorBuffers_.clear();
        anchorBusy_.clear();
        anchorConfigured_ = anchored && anchor_ != nullptr;
        if (!anchorConfigured_) return;
        // Four more than the HAL keeps in flight: one is pinned while the MIVI service copies it,
        // and the free one used longest ago is kept for the preview graph (takeAnchor).
        const uint32_t count = std::max<uint32_t>(anchor_->max_buffers, 4) + 4;
        for (uint32_t i = 0; i < count; ++i) {
            AHardwareBuffer_Desc d = {};
            d.width = anchor_->width;
            d.height = anchor_->height;
            d.layers = 1;
            d.format = anchor_->format;
            d.usage = anchor_->usage | AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY;
            AHardwareBuffer* b = nullptr;
            if (AHardwareBuffer_allocate(&d, &b) != 0) break;
            buffer_handle_t h = importBuffer(AHardwareBuffer_getNativeHandle(b));
            if (h == nullptr) {
                AHardwareBuffer_release(b);
                break;
            }
            anchorBuffers_.push_back(b);
            anchorHandles_.push_back(h);
        }
        anchorBusy_.assign(anchorHandles_.size(), 0);
        anchorUsed_.assign(anchorHandles_.size(), 0);
        // Mapped once for the preview copy (hyos_micam_anchor_copy).
        int mapped = 0;
        {
            std::lock_guard al(gAnchorLock);
            for (size_t i = 0; i < anchorBuffers_.size(); ++i) {
                AnchorState& state = gAnchorStates[anchorBuffers_[i]];
                if (mapAnchor(anchorHandles_[i], anchor_->width, anchor_->height, &state)) ++mapped;
            }
            if (mapped > 0) {
                const AnchorState& s = gAnchorStates[anchorBuffers_[0]];
                ALOGI("camera %d: anchor layout: luma pitch %u, chroma pitch %u (%s DMA-BUF), %s; %d of %zu mapped", id_,
                      s.yStride, s.uvStride, s.syncFd[1] >= 0 ? "own" : "same", s.vuOrder ? "V-U" : "U-V", mapped,
                      anchorBuffers_.size());
            } else if (!anchorBuffers_.empty()) {
                ALOGW("camera %d: anchor layout not readable: the preview is scaled", id_);
            }
        }
        ALOGI("camera %d: anchor preview stream %ux%u format 0x%x usage 0x%llx, %zu of %u buffers", id_,
              anchor_->width, anchor_->height, anchor_->format, static_cast<unsigned long long>(anchor_->usage),
              anchorHandles_.size(), count);
    }

    // True for a mirror stream (lock_ held).
    bool isMirror(const camera3_stream_t* stream) const {
        for (int32_t id : mirrors_) {
            auto it = streams_.find(id);
            if (it != streams_.end() && &it->second->stream == stream) return true;
        }
        return false;
    }

    // A request with a mirror buffer and no primary one (the photo requests carry one stream)
    // gets a primary buffer from the core, given back as a companion. False when the core has
    // none (the request fails like a refused buffer). Called without lock_.
    bool addPrimaryFor(const std::vector<StreamBuffer>& buffers, std::vector<StreamBuffer>& companions) {
        int32_t primary;
        bool mirror = false, have = false;
        {
            std::lock_guard lock(lock_);
            primary = primaryYuv_;
            if (primary < 0) return true;
            const std::vector<StreamBuffer>* lists[] = {&buffers, &companions};
            for (const auto* list : lists) {
                for (const auto& b : *list) {
                    mirror |= mirrors_.count(b.streamId) != 0;
                    have |= b.streamId == primary;
                }
            }
        }
        if (!mirror || have) return true;
        std::vector<StreamBuffer> one(1);
        one[0].streamId = primary;
        one[0].bufferId = 0;
        one[0].buffer = nullptr;
        one[0].acquireFence = -1;
        one[0].releaseFence = -1;
        if (!fetchBuffers(one)) {
            ALOGW("camera %d: no primary YUV buffer from the core for a copy", id_);
            return false;
        }
        companions.push_back(one[0]);
        return true;
    }

    // The mirror buffers whose primary buffer never came back (after a flush, or the close): each
    // goes back to the core as a failed buffer of its frame. Dropped, the core counted them at the HAL
    // for ever and kept their 4032x3024 buffers after the session: 46 x 18.3 MB (843 MB) held by the
    // service after a few sessions, the phone slow and warm (23/12/2026). Called without lock_.
    void returnPendingMirrors(const char* why) {
        std::vector<CaptureResult> results;
        std::vector<NotifyMsg> errors;
        std::vector<StreamBuffer> added;  // companions: back through returnStreamBuffers, as in fillMirrors
        size_t count = 0;
        {
            std::lock_guard lock(lock_);
            for (auto& [frame, list] : mirrorFrames_) {
                CaptureResult r;
                r.frameNumber = frame;
                r.partialResult = 0;
                r.result = wrapCopy(nullptr);
                r.inputBuffer.streamId = -1;
                r.inputBuffer.acquireFence = -1;
                r.inputBuffer.releaseFence = -1;
                for (camera3_stream_buffer_t& m : list) {
                    if (m.acquire_fence >= 0) ::close(m.acquire_fence);
                    m.acquire_fence = -1;
                    StreamBuffer sb;
                    bool companion = false;
                    if (!takeBuffer(m, sb, &companion)) continue;
                    sb.acquireFence = -1;
                    sb.releaseFence = -1;
                    ++count;
                    if (companion) {
                        companionFrames_.erase({frame, sb.streamId});
                        sb.status = CAMERA3_BUFFER_STATUS_OK;
                        added.push_back(std::move(sb));
                        continue;
                    }
                    sb.status = CAMERA3_BUFFER_STATUS_ERROR;
                    NotifyMsg e;
                    memset(&e, 0, sizeof(e));
                    e.type = CAMERA3_MSG_ERROR;
                    e.msg.error.frameNumber = frame;
                    e.msg.error.errorStreamId = sb.streamId;
                    e.msg.error.errorCode = CAMERA3_MSG_ERROR_BUFFER;
                    errors.push_back(e);
                    r.outputBuffers.push_back(std::move(sb));
                }
                if (!r.outputBuffers.empty()) results.push_back(std::move(r));
            }
            mirrorFrames_.clear();
        }
        if (count == 0) return;
        ALOGI("camera %d: %zu pending mirror buffer(s) returned (%s): %zu as failed in %zu frame(s), %zu unused companions",
              id_, count, why, count - added.size(), results.size(), added.size());
        if (!added.empty()) callback_->returnStreamBuffers(added);
        if (!results.empty()) {
            callback_->notify(errors);
            callback_->processCaptureResult(results);
        }
        bufferReturned();
    }

    // The mirror buffers of `frame` when its primary buffer `b` came back (lock_ held): each gets a
    // copy of the frame (or b's error status) and goes into `out`; `errors` gets the ERROR_BUFFER
    // notices of the failed ones.
    // A mirror buffer the adapter added itself (a companion, companionBuffers) is no buffer of the
    // frame for the core: it goes into `giveBack` (returnStreamBuffers), without the copy. Put into the
    // frame's result, the core ignored it and counted it at the HAL for ever: each still request of a
    // photo (one YUV stream, the mirror one added as its companion) kept one 4032x3024 buffer after the
    // session (23/12/2026: 6 x 18.3 MB per photo, the phone slow and warm after a few).
    void fillMirrors(uint32_t frame, const camera3_stream_buffer_t& b, std::vector<StreamBuffer>& out,
                     std::vector<NotifyMsg>& errors, std::vector<StreamBuffer>& giveBack) {
        auto it = mirrorFrames_.find(frame);
        if (it == mirrorFrames_.end()) return;
        if (b.release_fence >= 0) {
            struct pollfd p = {.fd = b.release_fence, .events = POLLIN, .revents = 0};
            while (poll(&p, 1, kFenceTimeoutMs) < 0 && errno == EINTR) {
            }
        }
        for (camera3_stream_buffer_t& m : it->second) {
            consumeFence(m.acquire_fence);
            m.acquire_fence = -1;
            auto known = inflight_.find(m.buffer);
            const bool added = known != inflight_.end() && known->second->companion;
            // The copy: on the MSCL (hyos_micam_yuv_copy, src/yuv_copy.cpp: a 1:1 pass, the bytes kept in
            // their order), on the CPU when it refuses. On the CPU it took 10-13 ms a frame for the 4032x3024
            // preview frames, about 24 a second (23/12/2026), a third of a big core.
            bool ok = false;
            if (!added && b.status == CAMERA3_BUFFER_STATUS_OK) {
                ok = hyos_micam_yuv_copy(*b.buffer, *m.buffer, m.stream->width, m.stream->height, 1, 1) == 0 ||
                     copyFrame(*b.buffer, *m.buffer, m.stream->width, m.stream->height);
            }
            StreamBuffer sb;
            bool companion = false;
            if (!takeBuffer(m, sb, &companion)) continue;
            sb.acquireFence = -1;
            sb.releaseFence = -1;
            if (companion) {
                companionFrames_.erase({frame, sb.streamId});
                sb.status = CAMERA3_BUFFER_STATUS_OK;
                giveBack.push_back(std::move(sb));
                continue;
            }
            sb.status = ok ? CAMERA3_BUFFER_STATUS_OK : CAMERA3_BUFFER_STATUS_ERROR;
            if (!ok) {
                NotifyMsg e;
                memset(&e, 0, sizeof(e));
                e.type = CAMERA3_MSG_ERROR;
                e.msg.error.frameNumber = frame;
                e.msg.error.errorStreamId = sb.streamId;
                e.msg.error.errorCode = CAMERA3_MSG_ERROR_BUFFER;
                errors.push_back(e);
            }
            out.push_back(std::move(sb));
        }
        mirrorFrames_.erase(it);
    }

    // A free anchor buffer for a request (lock_ held); false when there is none. A buffer the MIVI
    // service is copying from (hyos_micam_anchor_copy) is not free.
    bool takeAnchor(camera3_stream_buffer_t& out) {
        // The free buffer used longest ago: the one just back from the HAL keeps its frame until the
        // MIVI preview graph copied it (23/12/2026: taking the first free one reused a third of them).
        size_t pick = anchorHandles_.size();
        for (size_t i = 0; i < anchorHandles_.size(); ++i) {
            if (anchorBusy_[i] || anchorPinned(anchorBuffers_[i])) continue;
            if (pick == anchorHandles_.size() || anchorUsed_[i] < anchorUsed_[pick]) pick = i;
        }
        if (pick < anchorHandles_.size()) {
            const size_t i = pick;
            anchorUsed_[i] = ++anchorUseCount_;
            anchorBusy_[i] = 1;
            out.stream = anchor_.get();
            out.buffer = &anchorHandles_[i];
            out.status = CAMERA3_BUFFER_STATUS_OK;
            out.acquire_fence = -1;
            out.release_fence = -1;
            return true;
        }
        return false;
    }

    // An anchor buffer for a request that must carry one (`lock`, on lock_, held; released while it
    // waits). Without the anchor, the Samsung HAL takes the frame of the full-size YUV stream
    // through MCSC port 1 (MCSC_PREVIEW_CALLBACK) of the live pipe, which the fusion camera never
    // sets up for 4032x3024: the MCSC writes past its buffers, a System MMU page fault and a kernel
    // panic (24/12/2026, 0.4.2-0.4.3: "no free anchor buffer", then a request with PREVIEW(0) CB(1)
    // and "From [MCSC], SysMMU WRITE PAGE FAULT" on [M1P]). So the request waits for a buffer to
    // come back from the HAL or out of a preview copy, and fails when none does.
    bool waitForAnchor(std::unique_lock<std::mutex>& lock, camera3_stream_buffer_t& out, uint32_t frame) {
        if (takeAnchor(out)) return true;
        const auto start = std::chrono::steady_clock::now();
        const auto deadline = start + std::chrono::milliseconds(kAnchorWaitMs);
        while (!closed_ && std::chrono::steady_clock::now() < deadline) {
            // Copies unpin a buffer under gAnchorLock, without a wake-up here: a short wait.
            anchorFreed_.wait_for(lock, std::chrono::milliseconds(5));
            if (!closed_ && takeAnchor(out)) {
                static std::atomic<int> logged{0};
                if (logged++ < 10) {
                    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(
                            std::chrono::steady_clock::now() - start);
                    ALOGW("camera %d: frame %u: waited %lld ms for a free anchor buffer", id_, frame,
                          static_cast<long long>(waited.count()));
                }
                return true;
            }
        }
        ALOGE("camera %d: frame %u: no free anchor buffer (%zu)%s: request failed, not sent without it", id_, frame,
              anchorHandles_.size(), closed_ ? ", camera closed" : "");
        return false;
    }

    // Frees `buffer` if it is an anchor buffer (lock_ held); its AHardwareBuffer in *ahb.
    bool releaseAnchor(const buffer_handle_t* buffer, AHardwareBuffer** ahb = nullptr) {
        if (anchorHandles_.empty() || buffer < anchorHandles_.data() ||
            buffer >= anchorHandles_.data() + anchorHandles_.size()) {
            return false;
        }
        anchorBusy_[buffer - anchorHandles_.data()] = 0;
        if (ahb != nullptr) *ahb = anchorBuffers_[buffer - anchorHandles_.data()];
        return true;
    }

    // The AHardwareBuffer of an anchor buffer handle (lock_ held), null for another buffer.
    AHardwareBuffer* anchorBufferOf(const buffer_handle_t* buffer) const {
        if (anchorHandles_.empty() || buffer < anchorHandles_.data() ||
            buffer >= anchorHandles_.data() + anchorHandles_.size()) {
            return nullptr;
        }
        return anchorBuffers_[buffer - anchorHandles_.data()];
    }

    // Rolls a failed configuration back: the streams the HAL knew stay (lock_ held).
    void putBack(std::map<int32_t, std::unique_ptr<StreamEntry>>& next) {
        for (auto& [id, entry] : next) {
            if (entry->configured) streams_[id] = std::move(entry);
        }
    }

    using Key = std::pair<int32_t, uint64_t>;  // (stream id, buffer id)

    void dropStreamBuffers(int32_t stream) {
        for (auto it = cache_.begin(); it != cache_.end();) {
            if (it->first.first == stream) {
                freeBuffer(it->second.imported);
                it = cache_.erase(it);
            } else {
                ++it;
            }
        }
    }

    void removeCaches(const std::vector<BufferCache>& caches) {
        std::lock_guard lock(lock_);
        for (const BufferCache& c : caches) {
            auto it = cache_.find(Key(c.streamId, c.bufferId));
            if (it == cache_.end() || inflight_.count(&it->second.imported) != 0) continue;
            freeBuffer(it->second.imported);
            cache_.erase(it);
        }
    }

    // Replaces the buffers handed without a handle by buffers asked from the core (one per
    // stream entry, through IMicamDeviceCallback::requestStreamBuffers). Called without lock_.
    bool fetchBuffers(std::vector<StreamBuffer>& buffers, bool quiet = false) {
        std::vector<BufferRequest> wanted;
        std::vector<size_t> slots;
        for (size_t i = 0; i < buffers.size(); ++i) {
            if (buffers[i].bufferId != 0 || !isEmptyBuffer(buffers[i].buffer)) continue;
            wanted.push_back({buffers[i].streamId, 1});
            slots.push_back(i);
        }
        if (wanted.empty()) return true;
        std::vector<StreamBufferRet> got;
        BufferRequestStatus status = BufferRequestStatus::FAILED_UNKNOWN;
        callback_->requestStreamBuffers(
                wanted, [&](BufferRequestStatus s, const std::vector<StreamBufferRet>& r) {
                    status = s;
                    got = r;
                });
        std::vector<StreamBuffer> received;
        size_t filled = 0;
        for (size_t k = 0; k < slots.size(); ++k) {
            for (StreamBufferRet& ret : got) {
                if (ret.streamId != wanted[k].streamId || ret.status != 0 || ret.buffers.empty()) {
                    continue;
                }
                buffers[slots[k]] = ret.buffers.front();
                received.push_back(ret.buffers.front());
                ret.buffers.erase(ret.buffers.begin());
                ++filled;
                break;
            }
        }
        static std::atomic<int> logged{0};
        if (logged++ < 4 || (filled != slots.size() && !quiet)) {
            ALOGI("camera %d: asked the core for %zu buffers: status %d, got %zu", id_, slots.size(),
                  static_cast<int>(status), filled);
        }
        if (filled == slots.size()) return true;
        if (!received.empty()) callback_->returnStreamBuffers(received);
        return false;
    }

    // Fills `out` for one framework buffer and registers it as in flight. Called with lock_ held.
    int prepareBuffer(const StreamBuffer& in, camera3_stream_buffer_t& out) {
        auto stream = streams_.find(in.streamId);
        if (stream == streams_.end()) {
            ALOGE("camera %d: buffer for unknown stream %d", id_, in.streamId);
            return ILLEGAL_ARGUMENT;
        }
        auto inflight = std::make_unique<InFlight>();
        inflight->original = in;
        buffer_handle_t* handle;
        if (in.bufferId == 0) {
            inflight->owned = importBuffer(in.buffer);
            if (inflight->owned == nullptr) return INTERNAL_ERROR;
            handle = &inflight->owned;
        } else {
            const Key k(in.streamId, in.bufferId);
            Entry& entry = cache_[k];
            if (inflight_.count(&entry.imported) != 0) {
                ALOGE("camera %d: stream %d buffer %llu is already in flight", id_, in.streamId,
                      static_cast<unsigned long long>(in.bufferId));
                return ILLEGAL_ARGUMENT;
            }
            if (entry.imported == nullptr || (in.buffer != nullptr && in.buffer != entry.raw)) {
                if (in.buffer == nullptr) {
                    ALOGE("camera %d: stream %d buffer %llu has no handle", id_, in.streamId,
                          static_cast<unsigned long long>(in.bufferId));
                    cache_.erase(k);
                    return ILLEGAL_ARGUMENT;
                }
                freeBuffer(entry.imported);
                entry.raw = in.buffer;
                entry.imported = importBuffer(in.buffer);
                if (entry.imported == nullptr) {
                    ALOGE("camera %d: stream %d buffer %llu: import failed", id_, in.streamId,
                          static_cast<unsigned long long>(in.bufferId));
                    cache_.erase(k);
                    return INTERNAL_ERROR;
                }
            }
            handle = &entry.imported;
        }
        out.stream = &stream->second->stream;
        out.buffer = handle;
        out.status = CAMERA3_BUFFER_STATUS_OK;
        out.acquire_fence = dupFence(in.acquireFence);
        out.release_fence = -1;
        inflight_.emplace(handle, std::move(inflight));
        return OK;
    }

    // The MIVI capture plugins (rodin's, written for MediaTek) read YCbCr_420_888 as NV12, while the
    // Samsung HAL fills it as NV21: the first photo through the MIVI JPEG encoder had red and blue
    // swapped (06/12/2026). The frames of STILL_CAPTURE requests (the photo frames; the preview
    // path copies NV21 into the app's NV21 preview and stays as it is) get their chroma swapped
    // before they go back to the core: on the MSCL hardware scaler since 22/12/2026, on the CPU when
    // it is refused (gralloc.h). Called with lock_ held, before takeBuffer.
    // In a portrait session the photo takes its frames from the ZSL queue, filled by the preview
    // requests: its ZSL streams are left NV21 and our capbokeh swaps its input (11/12/2026: the
    // first portrait photo had red and blue swapped; swapping every ZSL frame here, on the result
    // thread, was followed by a core abort on a null preview buffer).
    void stillChroma(const camera3_stream_buffer_t& b) {
        auto it = inflight_.find(b.buffer);
        if (it == inflight_.end() || !it->second->still || b.status != CAMERA3_BUFFER_STATUS_OK) return;
        for (const auto& [id, entry] : streams_) {
            if (&entry->stream == b.stream) {
                if (entry->keepNv21) return;
                break;
            }
        }
        // Only the YUV photo frames: a RAW16 burst frame of the super night has no chroma plane.
        switch (b.stream->format) {
            case HAL_PIXEL_FORMAT_RAW16: case HAL_PIXEL_FORMAT_RAW10: case HAL_PIXEL_FORMAT_RAW12:
            case HAL_PIXEL_FORMAT_RAW_OPAQUE: case HAL_PIXEL_FORMAT_BLOB: return;
            default: break;
        }
        if (b.release_fence >= 0) {
            struct pollfd p = {.fd = b.release_fence, .events = POLLIN, .revents = 0};
            while (poll(&p, 1, kFenceTimeoutMs) < 0 && errno == EINTR) {
            }
        }
        bool hardware = false;
        const auto start = std::chrono::steady_clock::now();
        const bool ok = swapChroma(*b.buffer, b.stream->width, b.stream->height, &hardware);
        const long us = static_cast<long>(std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now() - start).count());
        static std::atomic<int> logged{0};
        static std::atomic<int> cpu{0};
        if (ok && !hardware) ++cpu;
        if (!ok || logged++ < 4 || (!hardware && cpu.load() <= 8)) {
            ALOGI("camera %d: still frame %ux%u: chroma %s in %ld us", id_, b.stream->width, b.stream->height,
                  !ok ? "not swapped (unknown layout)" : hardware ? "swapped to NV12 on the MSCL" : "swapped to NV12 on the CPU",
                  us);
        }
    }

    // Config "rawscale": the RAW16 frames (the super night burst) rewritten in place before they
    // go back to the core. The rodin ArcSoft super night takes MediaTek 14-bit RAW and subtracts a
    // black level near 1024 from its own per-sensor table (getBlackLevel, keyed by the rodin camera
    // mode); our 10-bit RAW with the black removed fell under it and the night photo came out
    // nearly black (09/12/2026). Called with lock_ held, before takeBuffer.
    void stillRaw(const camera3_stream_buffer_t& b) {
        const SessionOptions::RawScale& s = options_.rawScale;
        if (s.mul == 0 || b.status != CAMERA3_BUFFER_STATUS_OK || b.stream->format != HAL_PIXEL_FORMAT_RAW16) return;
        if (inflight_.find(b.buffer) == inflight_.end()) return;
        if (b.release_fence >= 0) {
            struct pollfd p = {.fd = b.release_fence, .events = POLLIN, .revents = 0};
            while (poll(&p, 1, kFenceTimeoutMs) < 0 && errno == EINTR) {
            }
        }
        const auto start = std::chrono::steady_clock::now();
        const bool ok = scaleRaw16(*b.buffer, b.stream->width, b.stream->height, s.mul, s.add, s.max);
        const long ms = static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count());
        static std::atomic<int> logged{0};
        if (!ok || logged++ < 8) {
            ALOGI("camera %d: RAW16 frame %ux%u: %s in %ld ms", id_, b.stream->width, b.stream->height,
                  ok ? "rescaled" : "not rescaled (unknown layout)", ms);
        }
    }

    // Takes a buffer back from the in-flight table (lock_ held).
    bool takeBuffer(const camera3_stream_buffer_t& hal, StreamBuffer& out, bool* companion = nullptr) {
        auto it = inflight_.find(hal.buffer);
        if (it == inflight_.end()) return false;
        out = it->second->original;
        if (companion != nullptr) *companion = it->second->companion;
        freeBuffer(it->second->owned);
        inflight_.erase(it);
        return true;
    }

    // The preview set is the streams of the last request with more than one buffer. A request
    // whose streams are a strict part of it gets one buffer of each missing stream from the
    // core (none if the core has none to give). Called without lock_.
    std::vector<StreamBuffer> companionBuffers(const std::vector<StreamBuffer>& buffers) {
        std::set<int> have;
        for (const auto& b : buffers) have.insert(b.streamId);
        std::vector<StreamBuffer> extra;
        {
            std::lock_guard lock(lock_);
            if (have.size() > 1) {
                previewSet_ = have;
                return extra;
            }
            for (int id : have) {
                if (previewSet_.count(id) == 0) return extra;
            }
            for (int id : previewSet_) {
                if (have.count(id) != 0 || streams_.count(id) == 0) continue;
                StreamBuffer b{};
                b.streamId = id;
                b.bufferId = 0;
                b.buffer = nullptr;
                b.acquireFence = -1;
                b.releaseFence = -1;
                extra.push_back(b);
            }
        }
        if (extra.empty() || fetchBuffers(extra)) return extra;
        return {};
    }

    // Returns to the core the buffers of a request that did not reach the HAL.
    void giveBack(std::vector<StreamBuffer> buffers, const std::vector<StreamBuffer>& more) {
        buffers.insert(buffers.end(), more.begin(), more.end());
        if (!buffers.empty()) callback_->returnStreamBuffers(buffers);
    }

    int processOne(const CaptureRequest& request) {
        camera3_capture_request_t hal = {};
        camera3_stream_buffer_t input = {};
        std::vector<camera3_stream_buffer_t> outputs(request.outputBuffers.size());
        std::vector<std::string> physicalIds;
        std::vector<const char*> physicalNames;
        std::vector<const camera_metadata_t*> physicalSettings;
        hal.frame_number = request.frameNumber;
        // Metadata-only request (no buffer): the MIVI core sends one first, with the initial
        // settings; the MediaTek HAL takes it, camera3 refuses it (-EINVAL), and the next
        // requests come with null settings ("repeat"), so the Samsung HAL started its pipeline
        // without them (frame rate 0, FLITE S_FMT refused, no frame, 04/12/2026). It is not sent:
        // the core gets ERROR_REQUEST for it, and its settings go with the next request that
        // has none.
        if (request.outputBuffers.empty() && request.inputBuffer.streamId < 0) {
            {
                std::lock_guard lock(lock_);
                if (settingsOf(request.settings) != nullptr) pendingSettings_ = request.settings;
            }
            std::vector<NotifyMsg> msgs(1);
            memset(&msgs[0], 0, sizeof(msgs[0]));
            msgs[0].type = CAMERA3_MSG_ERROR;
            msgs[0].msg.error.frameNumber = request.frameNumber;
            msgs[0].msg.error.errorStreamId = -1;
            msgs[0].msg.error.errorCode = CAMERA3_MSG_ERROR_REQUEST;
            callback_->notify(msgs);
            return OK;
        }
        std::shared_ptr<MiMetadata> carried;
        hal.settings = settingsOf(request.settings);
        {
            std::lock_guard lock(lock_);
            if (hal.settings == nullptr && pendingSettings_) {
                carried = pendingSettings_;
                hal.settings = settingsOf(carried);
            }
            pendingSettings_.reset();
        }
        // The core sends partial settings: only the entries it changes (the zoom crop region, the
        // exposure compensation, the AF regions and trigger...), on the requests where it changes
        // them. camera3 takes non-null settings as the complete set, so the Samsung HAL put every
        // entry left out back to its default on the next such request: the zoom held for one
        // frame and the preview went back to 1x, the exposure compensation only flickered
        // (06/12/2026). The HAL gets the accumulated state instead (state_): on the first request
        // after a configuration the HAL's PREVIEW template under the core's settings (04/12/2026:
        // it started with frame rate 0), then the last state under each new set.
        std::shared_ptr<MiMetadata> merged;
        bool first;
        {
            std::lock_guard lock(lock_);
            first = !state_;
            if (first || hal.settings != nullptr || resend_) {
                const camera_metadata_t* base =
                        first ? device_->ops->construct_default_request_settings(device_, CAMERA3_TEMPLATE_PREVIEW)
                              : settingsOf(state_);
                merged = overlay(base, hal.settings);
            }
        }
        std::shared_ptr<MiMetadata> zoomed;  // merged as the seamless zoom camera takes it
        if (merged) {
            const camera_metadata_t* own = hal.settings;
            hal.settings = settingsOf(merged);
            float zoom = 0.0f;
            zoomed = fusionSettings(hal.settings, options_, &zoom);
            if (zoomed) {
                hal.settings = settingsOf(zoomed);
                gFusionZoom.store(zoom, std::memory_order_relaxed);
                if (std::fabs(zoom - lastZoom_) > 0.005f) {
                    ALOGI("camera %d: zoom %.2f (HAL crop up to %.1fx)", id_, zoom, options_.fusionHalMax);
                    lastZoom_ = zoom;
                }
            }
            if (first) {
                ALOGI("camera %d: first settings: %zu core entries (fps %s), %zu sent (fps %s)", id_,
                      own != nullptr ? get_camera_metadata_entry_count(own) : 0, fpsRange(own).c_str(),
                      hal.settings != nullptr ? get_camera_metadata_entry_count(hal.settings) : 0,
                      fpsRange(hal.settings).c_str());
            }
        }
        // A STILL_CAPTURE request makes the Samsung HAL move its YUV stream to the reprocessing
        // path ("CALLBACK stream will be replaced with CALLBACK_STALL", PURE_ALWAYS_REPROCESSING):
        // the MIVI multi-frame capture sends six such requests, the HAL reprocessed them one by
        // one and stalled the whole pipeline ~2 s, longer than the core waits for the frame
        // (ZSLProcessor, 3 x 500 ms), so the photo failed (05/12/2026). The stream already
        // carries full-size frames for the preview, so the request goes as PREVIEW.
        // Test switch (23/12/2026): with /data/vendor/camera/hyos_still_reprocess the request keeps its
        // STILL_CAPTURE intent, so the Samsung HAL reprocesses it (and applies its MCSC flip).
        std::shared_ptr<MiMetadata> streaming;
        bool still = false;
        if (hal.settings != nullptr) {
            camera_metadata_ro_entry_t e;
            const bool keepStill = access("/data/vendor/camera/hyos_still_reprocess", F_OK) == 0;
            if (keepStill && find_camera_metadata_ro_entry(hal.settings, ANDROID_CONTROL_CAPTURE_INTENT, &e) == 0 &&
                e.count == 1 && e.data.u8[0] == ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE) {
                still = true;
                ALOGI("camera %d: frame %u: still capture kept (reprocessing test)", id_, request.frameNumber);
                // ISP multi-frame still test (23/12/2026): /data/vendor/camera/hyos_mfstill holds "<hint> <count>"; the
                // request gets samsung.android.control.dynamicShotHint = hint and dynamicShotDeviceInfo = count
                // (the HAL's checkAndSetupTnrMfStillCapture: hint mode 0 with subtype 205-208 or 256, 1-7 frames).
                // One hinted request makes the HAL add count - 1 internal frames, which take the bayer of the
                // next frames marked for capture (those of the following still requests), so only the first
                // still of a burst gets the hint; "all" as a third word hints every one.
                const bool burstStart = request.frameNumber != mfLastStill_ + 1;
                mfLastStill_ = request.frameNumber;
                if (FILE* f = fopen("/data/vendor/camera/hyos_mfstill", "re")) {
                    long long hint = 0, count = 0;
                    char scope[8] = {};
                    const int got = fscanf(f, "%lli %lli %7s", &hint, &count, scope);
                    fclose(f);
                    const bool hintThis = burstStart || strcmp(scope, "all") == 0;
                    // The HAL keeps the last value of its vendor controls, so the other stills of the burst clear
                    // the hint explicitly.
                    if (!hintThis) hint = count = 0;
                    if (got >= 2 && options_.dynamicShotHintTag != 0 && options_.dynamicShotInfoTag != 0) {
                        Metadata own(clone_camera_metadata(hal.settings));
                        auto put = [&own](uint32_t tag, int type, long long v) {
                            if (type == TYPE_INT64) {
                                int64_t x = v;
                                own.update(tag, &x, TYPE_INT64, 1);
                            } else if (type == TYPE_BYTE) {
                                uint8_t x = static_cast<uint8_t>(v);
                                own.update(tag, &x, TYPE_BYTE, 1);
                            } else {
                                int32_t x = static_cast<int32_t>(v);
                                own.update(tag, &x, TYPE_INT32, 1);
                            }
                        };
                        put(options_.dynamicShotHintTag, options_.dynamicShotHintType, hint);
                        put(options_.dynamicShotInfoTag, options_.dynamicShotInfoType, count);
                        streaming = std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
                        hal.settings = settingsOf(streaming);
                        ALOGI("camera %d: frame %u: dynamicShotHint %#llx, dynamicShotDeviceInfo %#llx (MF still test)", id_,
                              request.frameNumber, hint, count);
                    }
                }
            } else if (find_camera_metadata_ro_entry(hal.settings, ANDROID_CONTROL_CAPTURE_INTENT, &e) == 0 &&
                e.count == 1 && e.data.u8[0] == ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE) {
                Metadata own(clone_camera_metadata(hal.settings));
                uint8_t intent = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;
                own.update(ANDROID_CONTROL_CAPTURE_INTENT, &intent, TYPE_BYTE, 1);
                streaming = std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
                hal.settings = settingsOf(streaming);
                still = true;
                ALOGI("camera %d: frame %u: still capture sent as preview", id_, request.frameNumber);
            }
        }
        // Config "nightexp": a super night burst frame (a RAW16 buffer while the scene is dark) goes
        // with manual exposure. The MediaTek HAL lengthens the burst frames itself from the super
        // night checker; the Samsung HAL kept the preview's exposure, and the merged night RAW came
        // out at 12-18 DN of 1023 (09/12/2026). Exposure × ISO of the last auto-exposed frame times
        // the gain, spent on the exposure time up to the cap first, then on ISO.
        std::shared_ptr<MiMetadata> nightSettings;
        const SessionOptions::Night& night = options_.night;
        const SessionOptions::Hdr& hdr = options_.hdr;
        // Config "hdr": the app's HDR mode rides on its requests (the policy reads the same key,
        // DeviceSessionPolicy::updateHdrSettings).
        bool hdrFrame = false;
        int32_t hdrCompensation = 0;
        if (hdr.mode && hal.settings != nullptr) {
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(hal.settings, hdr.statusTag, &e) == 0 && e.count > 0) {
                const int mode = hdr.statusInt32 ? e.data.i32[0] : e.data.u8[0];
                if (hdr.mode->exchange(mode) != mode) ALOGI("camera %d: app HDR mode %d", id_, mode);
            }
            // A RAW HDR burst frame (RawHdrPhotographer sets xiaomi.hdr.raw.enabled and the frame's
            // EV as android.control.aeExposureCompensation).
            if (find_camera_metadata_ro_entry(hal.settings, hdr.rawTag, &e) == 0 && e.count > 0 && e.data.u8[0]) {
                hdrFrame = true;
                if (find_camera_metadata_ro_entry(hal.settings, ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION, &e) == 0 &&
                    e.count > 0) {
                    hdrCompensation = e.data.i32[0];
                }
            }
        }
        const bool nightFrame = night.expGain > 0 && night.dark && night.dark->load();
        // "nightexp ... yuv": the multi-frame YUV photo burst (still capture requests) instead.
        const bool yuvNight = nightFrame && night.yuv && still;
        // "hdr ... yuv": with the app's HDR not off, the multi-frame YUV photo burst at ev[0] when the
        // preview the ISP wrote last has at least kHdrClippedShare of blown highlights, decided at the
        // burst's first frame for all of them (the app on nezha offers off and automatic only, "HDR A",
        // which it sends as mode 2). A dark scene stays with the night.
        bool yuvHdr = false;
        if (hdr.yuv && hdr.mode && still && !nightFrame && hdr.compensationStep > 0 && hdr.ev[0] < 0) {
            const int mode = hdr.mode->load(std::memory_order_relaxed);
            if (request.frameNumber != lastStillFrame_ + 1) {
                burstHdr_ = false;
                if (mode != 0) {
                    const double share = anchorClippedShare();
                    // Test switch: /data/vendor/camera/hyos_hdr_force takes every automatic burst as HDR.
                    burstHdr_ = share >= kHdrClippedShare || access("/data/vendor/camera/hyos_hdr_force", F_OK) == 0;
                    ALOGI("camera %d: frame %u: automatic HDR: %.1f%% of the preview blown: %s", id_,
                          request.frameNumber, share * 100, burstHdr_ ? "HDR burst" : "normal burst");
                }
            }
            lastStillFrame_ = request.frameNumber;
            yuvHdr = burstHdr_;
        }
        if ((nightFrame || yuvHdr || (hdrFrame && hdr.compensationStep > 0)) && night.autoExposureNs && night.autoIso) {
            bool raw = false;
            {
                std::lock_guard lock(lock_);
                for (const auto& b : request.outputBuffers) {
                    auto it = streams_.find(b.streamId);
                    raw |= it != streams_.end() && it->second->stream.format == HAL_PIXEL_FORMAT_RAW16;
                }
            }
            const int64_t baseNs = night.autoExposureNs->load(std::memory_order_relaxed);
            const int32_t baseIso = night.autoIso->load(std::memory_order_relaxed);
            const camera_metadata_t* from = hal.settings;
            if ((raw || yuvNight || yuvHdr) && from == nullptr) {
                std::lock_guard lock(lock_);
                if (state_) from = settingsOf(state_);
            }
            if (raw && !nightFrame && from != nullptr && baseNs > 0 && baseIso > 0) {
                // RAW HDR: the frame's EV on the exposure time, ISO kept (a shorter frame keeps the
                // highlights; the merge and the local tone map lift the shadows).
                const double stops = std::clamp(hdrCompensation * hdr.compensationStep, -4.0, 2.0);
                int64_t exposureNs = static_cast<int64_t>(static_cast<double>(baseNs) * std::exp2(stops));
                exposureNs = std::clamp<int64_t>(exposureNs, 100000, std::max<int64_t>(baseNs, 100000) * 4);
                int32_t iso = baseIso;
                Metadata own(clone_camera_metadata(from));
                uint8_t aeOff = ANDROID_CONTROL_AE_MODE_OFF;
                own.update(ANDROID_CONTROL_AE_MODE, &aeOff, TYPE_BYTE, 1);
                own.update(ANDROID_SENSOR_EXPOSURE_TIME, &exposureNs, TYPE_INT64, 1);
                own.update(ANDROID_SENSOR_SENSITIVITY, &iso, TYPE_INT32, 1);
                int64_t frameNs = std::max<int64_t>(exposureNs, 33333333);
                own.update(ANDROID_SENSOR_FRAME_DURATION, &frameNs, TYPE_INT64, 1);
                nightSettings = std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
                hal.settings = settingsOf(nightSettings);
                ALOGI("camera %d: frame %u: HDR burst frame at %.2f ms ISO %d (compensation %d, %+.2f EV; auto "
                      "%.2f ms)",
                      id_, request.frameNumber, exposureNs / 1e6, iso, hdrCompensation, stops, baseNs / 1e6);
            } else if (raw && hdrFrame) {
                ALOGW("camera %d: frame %u: HDR burst frame without a base exposure; auto exposure kept", id_,
                      request.frameNumber);
            }
            if (!raw && yuvHdr && from != nullptr && baseNs > 0 && baseIso > 0) {
                // The YUV HDR frame: shorter by ev[0], ISO kept; its result tells our merge the gain.
                const double stops = std::clamp(hdr.ev[0] * hdr.compensationStep, -4.0, 0.0);
                int64_t exposureNs = static_cast<int64_t>(static_cast<double>(baseNs) * std::exp2(stops));
                exposureNs = std::max<int64_t>(exposureNs, 100000);
                const float gain = static_cast<float>(static_cast<double>(baseNs) / exposureNs);
                int32_t iso = baseIso;
                Metadata own(clone_camera_metadata(from));
                uint8_t aeOff = ANDROID_CONTROL_AE_MODE_OFF;
                own.update(ANDROID_CONTROL_AE_MODE, &aeOff, TYPE_BYTE, 1);
                own.update(ANDROID_SENSOR_EXPOSURE_TIME, &exposureNs, TYPE_INT64, 1);
                own.update(ANDROID_SENSOR_SENSITIVITY, &iso, TYPE_INT32, 1);
                int64_t frameNs = std::max<int64_t>(exposureNs, 33333333);
                own.update(ANDROID_SENSOR_FRAME_DURATION, &frameNs, TYPE_INT64, 1);
                nightSettings = std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
                hal.settings = settingsOf(nightSettings);
                {
                    std::lock_guard lock(lock_);
                    while (hdrGains_.size() >= 32) hdrGains_.erase(hdrGains_.begin());
                    hdrGains_[request.frameNumber] = gain;
                }
                ALOGI("camera %d: frame %u: HDR YUV photo frame at %.2f ms ISO %d (%+.2f EV, auto %.2f ms; gain %.2f)",
                      id_, request.frameNumber, exposureNs / 1e6, iso, stops, baseNs / 1e6, gain);
            }
            if ((raw ? nightFrame && !night.yuv : yuvNight) && from != nullptr && baseNs > 0 && baseIso > 0) {
                const double want = static_cast<double>(baseNs) * baseIso * night.expGain;  // ns × ISO
                int64_t exposureNs = std::min<int64_t>(static_cast<int64_t>(want / baseIso),
                                                       static_cast<int64_t>(night.expMaxMs * 1e6));
                exposureNs = std::max<int64_t>(exposureNs, baseNs);
                int32_t iso = static_cast<int32_t>(std::lround(want / static_cast<double>(exposureNs)));
                iso = std::clamp(iso, std::min(baseIso, night.expMaxIso), night.expMaxIso);
                Metadata own(clone_camera_metadata(from));
                uint8_t aeOff = ANDROID_CONTROL_AE_MODE_OFF;
                own.update(ANDROID_CONTROL_AE_MODE, &aeOff, TYPE_BYTE, 1);
                own.update(ANDROID_SENSOR_EXPOSURE_TIME, &exposureNs, TYPE_INT64, 1);
                own.update(ANDROID_SENSOR_SENSITIVITY, &iso, TYPE_INT32, 1);
                own.update(ANDROID_SENSOR_FRAME_DURATION, &exposureNs, TYPE_INT64, 1);
                nightSettings = std::make_shared<MiMetadata>(Metadata::create(own.toAndroidMetaReleaseImpl()));
                hal.settings = settingsOf(nightSettings);
                ALOGI("camera %d: frame %u: night %s frame at %.1f ms ISO %d (auto %.1f ms ISO %d, x%.1f)", id_,
                      request.frameNumber, raw ? "RAW burst" : "YUV photo", exposureNs / 1e6, iso, baseNs / 1e6, baseIso,
                      night.expGain);
            }
        }
        // With HAL buffer management (the framework side declares it for the core) the core also
        // hands its internal streams without buffers, and the adapter asks for them
        // (05/12/2026: bufferId 0 and an empty placeholder on both internal streams).
        // The framework refuses a buffer past the stream's max_buffers. At 60 fps the Samsung HAL
        // keeps up to 8 of the preview stream's 9 in flight, so one late frame of the app's
        // preview made the core's request fail, and the failed request closed the camera
        // (cameraserver: "request too much buffers ... at HAL: 9", 06/12/2026). Like a framework
        // blocking on dequeueBuffer, the adapter waits for the HAL to give a buffer back and asks
        // again, for up to kFetchWait.
        std::vector<StreamBuffer> buffers = request.outputBuffers;
        bool fetched = fetchBuffers(buffers, true);
        const auto deadline = std::chrono::steady_clock::now() + kFetchWait;
        int retries = 0;
        while (!fetched && !isClosed() && std::chrono::steady_clock::now() < deadline) {
            waitForReturnedBuffer(deadline);
            buffers = request.outputBuffers;
            fetched = fetchBuffers(buffers, true);
            ++retries;
        }
        if (retries != 0) {
            static std::atomic<int> logged{0};
            if (logged++ < 20 || !fetched) {
                ALOGW("camera %d: frame %u: buffers %s after %d retries", id_, request.frameNumber,
                      fetched ? "received" : "still refused", retries);
            }
        }
        if (!fetched) {
            buffers = request.outputBuffers;
            fetched = fetchBuffers(buffers);  // logs a refusal
        }
        if (!fetched) {
            if (carried) {
                std::lock_guard lock(lock_);
                if (!pendingSettings_) pendingSettings_ = carried;
            }
            return INTERNAL_ERROR;
        }
        // Buffers asked from the core for this request go back to it on any failure below. With
        // HAL buffer management the core counts them at the HAL until they come back in a result
        // or through returnStreamBuffers; a failed request gave back only the companions, so the
        // core kept its stream buffers for good, also after the session closed (14/12/2026: 59
        // 4032x3024 buffers, 1 GB, held by the service after one session whose requests all failed
        // in the Samsung HAL; 2.1 GB after a day, the phone swapping and the rear camera dead).
        std::vector<StreamBuffer> fromCore;
        for (size_t i = 0; i < buffers.size() && i < request.outputBuffers.size(); ++i) {
            const StreamBuffer& asked = request.outputBuffers[i];
            if (asked.bufferId == 0 && isEmptyBuffer(asked.buffer)) fromCore.push_back(buffers[i]);
        }
        // Streams of the preview set missing from this request (the photo requests carry only
        // the full-size stream): with them out, the Samsung HAL turns off the ISP output of the
        // full-size stream (MCSC_PREVIEW_CALLBACK request 1 -> 0) and returns those buffers
        // unfilled after ~2 s, so the MIVI capture failed (05/12/2026). The adapter adds one
        // buffer of each missing stream, asked from the core, and gives it back when the HAL
        // returns it; the core never sees it in a result.
        std::vector<StreamBuffer> companions = companionBuffers(buffers);
        if (!addPrimaryFor(buffers, companions)) {
            giveBack(fromCore, companions);
            if (carried) {
                std::lock_guard lock(lock_);
                if (!pendingSettings_) pendingSettings_ = carried;
            }
            return INTERNAL_ERROR;
        }
        const size_t asked = buffers.size();
        buffers.insert(buffers.end(), companions.begin(), companions.end());
        outputs.resize(buffers.size());
        outputs.reserve(buffers.size() + 1);  // the anchor buffer: `registered` points into outputs
        std::vector<camera3_stream_buffer_t> halOutputs;  // outputs without the mirror buffers
        std::vector<camera3_stream_buffer_t*> registered;
        // The anchor buffer, before any buffer of the request is registered (waitForAnchor may
        // release lock_). No anchor next to a RAW buffer: the Samsung HAL takes such a request
        // through its RAW capture with reprocessing, where the preview output has no buffer entity
        // (setDstBufferState "Could not find entity, pipeID(203)"), and it aborted ("reprocessing
        // fail!!! pipeId 209") on the night burst (23/12/2026). Every other request of an anchored
        // configuration carries one (waitForAnchor).
        camera3_stream_buffer_t anchor = {};
        bool anchored = false;
        {
            std::unique_lock lock(lock_);
            bool rawOut = false;
            for (const StreamBuffer& b : buffers) {
                auto it = streams_.find(b.streamId);
                if (it == streams_.end()) continue;
                const int format = it->second->stream.format;
                rawOut |= format == HAL_PIXEL_FORMAT_RAW16 || format == HAL_PIXEL_FORMAT_RAW10 ||
                          format == HAL_PIXEL_FORMAT_RAW12 || format == HAL_PIXEL_FORMAT_RAW_OPAQUE;
            }
            if (rawOut && anchorConfigured_) {
                static std::atomic<int> logged{0};
                if (logged++ < 4) ALOGI("camera %d: frame %u: RAW request, no anchor buffer", id_, request.frameNumber);
            }
            if (!rawOut && anchorConfigured_) {
                anchored = waitForAnchor(lock, anchor, request.frameNumber);
                if (!anchored && carried && !pendingSettings_) pendingSettings_ = carried;
            }
            if (!rawOut && anchorConfigured_ && !anchored) {
                lock.unlock();
                giveBack(fromCore, companions);
                return INTERNAL_ERROR;
            }
        }
        int status = OK;
        {
            std::lock_guard lock(lock_);
            for (size_t i = 0; i < outputs.size() && status == OK; ++i) {
                status = prepareBuffer(buffers[i], outputs[i]);
                if (status == OK) registered.push_back(&outputs[i]);
                if (status == OK && still && i < asked) inflight_[outputs[i].buffer]->still = true;
                if (status == OK && i >= asked) {
                    inflight_[outputs[i].buffer]->companion = true;
                    companionFrames_.insert({request.frameNumber, buffers[i].streamId});
                }
            }
            const StreamBuffer& in = request.inputBuffer;
            if (status == OK && in.streamId >= 0 && (in.buffer != nullptr || in.bufferId != 0)) {
                status = prepareBuffer(in, input);
                if (status == OK) {
                    registered.push_back(&input);
                    hal.input_buffer = &input;
                }
            }
            if (status != OK) {
                for (auto* b : registered) unprepare(*b);
                for (const auto& c : companions) companionFrames_.erase({request.frameNumber, c.streamId});
                if (carried && !pendingSettings_) pendingSettings_ = carried;
                if (anchored) {
                    releaseAnchor(anchor.buffer);
                    anchorFreed_.notify_all();
                }
            } else {
                if (anchored) {
                    outputs.push_back(anchor);
                    // The preview of this frame for every core buffer of the request (and the
                    // mirror buffers, filled from the primary one).
                    markAnchor(anchorBufferOf(anchor.buffer), request.frameNumber, outputs, anchor_.get());
                }
                // Mirror buffers stay here until the primary stream's frame comes back.
                bool primaryGoes = false;
                for (const auto& o : outputs) {
                    const bool mirror = isMirror(o.stream);
                    if (mirror) {
                        mirrorFrames_[request.frameNumber].push_back(o);
                    } else {
                        halOutputs.push_back(o);
                        primaryGoes |= primaryYuv_ >= 0 && o.stream == &streams_.at(primaryYuv_)->stream;
                    }
                }
                if (!primaryGoes && mirrorFrames_.count(request.frameNumber) != 0) {
                    ALOGW("camera %d: frame %u: no primary YUV buffer for its copy", id_, request.frameNumber);
                }
            }
        }
        if (status != OK) {
            giveBack(fromCore, companions);
            return status;
        }
        hal.num_output_buffers = static_cast<uint32_t>(halOutputs.size());
        hal.output_buffers = halOutputs.data();
        if (!request.physicalCameraSettings.empty() &&
            device_->common.version >= CAMERA_DEVICE_API_VERSION_3_5) {
            for (const auto& p : request.physicalCameraSettings) {
                physicalIds.push_back(std::to_string(p.physicalCameraId));
                physicalSettings.push_back(settingsOf(p.settings));
            }
            for (const auto& s : physicalIds) physicalNames.push_back(s.c_str());
            hal.num_physcam_settings = static_cast<uint32_t>(physicalIds.size());
            hal.physcam_id = physicalNames.data();
            hal.physcam_settings = physicalSettings.data();
        }
        if (hal.settings != nullptr) {
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(hal.settings, ANDROID_CONTROL_AF_MODE, &e) == 0 && e.count == 1) {
                afMode_ = e.data.u8[0];
            }
        }
        if (options_.fusionHalMax > 0.0f) {
            // lastZoom_ is the zoom of these settings (sticky: unchanged settings keep it).
            const float crop = std::max(1.0f, lastZoom_ / options_.fusionHalMax);
            std::lock_guard lock(lock_);
            for (const auto& o : outputs)
                if (o.buffer != nullptr && o.stream != anchor_.get()) markCrop(*o.buffer, crop);
        }
        int err = device_->ops->process_capture_request(device_, &hal);
        if (err == 0) progress(requests_, "request", hal.num_output_buffers);
        if (err != 0) {
            ALOGE("camera %d: process_capture_request frame %u: %d", id_, request.frameNumber, err);
            {
                std::lock_guard lock(lock_);
                for (auto* b : registered) unprepare(*b);
                for (const auto& b : outputs) releaseAnchor(b.buffer);
                anchorFreed_.notify_all();
                mirrorFrames_.erase(request.frameNumber);
                for (const auto& c : companions) companionFrames_.erase({request.frameNumber, c.streamId});
                if (carried && !pendingSettings_) pendingSettings_ = carried;
            }
            giveBack(fromCore, companions);
            return toStatus(err);
        }
        if (merged) {
            const camera_metadata_t* sent = settingsOf(merged);
            std::lock_guard lock(lock_);
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(sent, ANDROID_CONTROL_CAPTURE_INTENT, &e) == 0 && e.count == 1 &&
                e.data.u8[0] != ANDROID_CONTROL_CAPTURE_INTENT_STILL_CAPTURE) {
                steadyIntent_ = e.data.u8[0];
            }
            auto steady = withoutOneShots(sent, steadyIntent_);
            resend_ = steady != nullptr;
            state_ = steady ? steady : merged;
        }
        if (nightSettings) {
            // The HAL repeats the last settings on a request without any: the next one carries
            // the auto-exposed state again.
            std::lock_guard lock(lock_);
            resend_ = true;
        }
        return OK;
    }

    // Removes a buffer the HAL did not take (lock_ held); closes the duplicated acquire fence.
    void unprepare(camera3_stream_buffer_t& b) {
        if (b.acquire_fence >= 0) ::close(b.acquire_fence);
        b.acquire_fence = -1;
        StreamBuffer ignored;
        takeBuffer(b, ignored);
    }

    void result(const camera3_capture_result_t* r) {
        std::vector<CaptureResult> results(1);
        CaptureResult& out = results[0];
        out.frameNumber = r->frame_number;
        out.partialResult = r->partial_result;
        // A YUV HDR burst frame ("hdr ... yuv"): its gain goes with its result carrying the exposure.
        float hdrGain = 0.0f;
        if (options_.hdr.yuv && r->result != nullptr) {
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(r->result, ANDROID_SENSOR_EXPOSURE_TIME, &e) == 0) {
                std::lock_guard lock(lock_);
                auto it = hdrGains_.find(r->frame_number);
                if (it != hdrGains_.end()) {
                    hdrGain = it->second;
                    hdrGains_.erase(it);
                }
            }
        }
        out.result = resultCopy(r->result, id_, afMode_.load(), options_, &activePhysical_, hdrGain);
        out.inputBuffer.streamId = -1;
        out.inputBuffer.acquireFence = -1;
        out.inputBuffer.releaseFence = -1;
        std::vector<int> fences;
        std::vector<StreamBuffer> giveBack;
        bool anchorOnly = false;  // an anchor buffer came back (the core never sees it)
        std::vector<std::pair<AHardwareBuffer*, bool>> anchorsBack;  // ready for the preview copy once fenced
        std::vector<StreamBuffer> mirrored;  // mirror buffers filled from this result's primary buffer
        std::vector<NotifyMsg> mirrorErrors;
        {
            std::lock_guard lock(lock_);
            for (uint32_t i = 0; i < r->num_output_buffers; ++i) {
                const camera3_stream_buffer_t& b = r->output_buffers[i];
                AHardwareBuffer* anchorBuffer = nullptr;
                if (releaseAnchor(b.buffer, &anchorBuffer)) {
                    if (b.release_fence >= 0) fences.push_back(b.release_fence);
                    anchorsBack.emplace_back(anchorBuffer, b.status == CAMERA3_BUFFER_STATUS_OK);
                    anchorOnly = true;
                    continue;
                }
                StreamBuffer sb;
                bool companion = false;
                stillChroma(b);
                stillRaw(b);
                if (primaryYuv_ >= 0 && streams_.count(primaryYuv_) != 0 &&
                    b.stream == &streams_.at(primaryYuv_)->stream) {
                    fillMirrors(r->frame_number, b, mirrored, mirrorErrors, giveBack);
                }
                if (!takeBuffer(b, sb, &companion)) {
                    ALOGE("camera %d: frame %u: unknown output buffer", id_, r->frame_number);
                    if (b.release_fence >= 0) fences.push_back(b.release_fence);
                    continue;
                }
                sb.status = b.status;
                sb.acquireFence = -1;
                sb.releaseFence = -1;
                if (b.release_fence >= 0) fences.push_back(b.release_fence);
                if (companion) {
                    companionFrames_.erase({r->frame_number, sb.streamId});
                    sb.status = CAMERA3_BUFFER_STATUS_OK;
                    giveBack.push_back(std::move(sb));
                    continue;
                }
                out.outputBuffers.push_back(std::move(sb));
            }
            if (r->input_buffer != nullptr) {
                StreamBuffer sb;
                if (takeBuffer(*r->input_buffer, sb)) {
                    sb.status = r->input_buffer->status;
                    sb.acquireFence = -1;
                    sb.releaseFence = -1;
                    out.inputBuffer = std::move(sb);
                }
                if (r->input_buffer->release_fence >= 0) fences.push_back(r->input_buffer->release_fence);
            }
            for (auto& m : mirrored) out.outputBuffers.push_back(std::move(m));
        }
        if (!mirrorErrors.empty()) callback_->notify(mirrorErrors);
        for (int fd : fences) consumeFence(fd);
        for (const auto& [buffer, ok] : anchorsBack) anchorBack(buffer, r->frame_number, ok);
        if (!anchorsBack.empty()) anchorFreed_.notify_all();  // a request waiting for an anchor buffer
        if (device_->common.version >= CAMERA_DEVICE_API_VERSION_3_5) {
            for (uint32_t i = 0; i < r->num_physcam_metadata; ++i) {
                PhysicalCameraMetadata p;
                p.physicalCameraId = atoi(r->physcam_ids[i]);
                p.metadata = wrapCopy(r->physcam_metadata[i]);
                out.physicalCameraMetadata.push_back(std::move(p));
            }
        }
        if (!giveBack.empty()) callback_->returnStreamBuffers(giveBack);
        // A result that only carried companion or anchor buffers is not the core's.
        if (r->result == nullptr && out.outputBuffers.empty() && r->input_buffer == nullptr &&
            r->num_physcam_metadata == 0 && (!giveBack.empty() || anchorOnly)) {
            return;
        }
        progress(results_, "result", static_cast<uint32_t>(out.outputBuffers.size()));
        callback_->processCaptureResult(results);
        if (!out.outputBuffers.empty() || !giveBack.empty()) bufferReturned();
    }

    // A buffer went back to the core: wakes a request waiting for one (fetchBuffers retry).
    void bufferReturned() {
        {
            std::lock_guard lock(returnedLock_);
            ++returnedCount_;
        }
        returned_.notify_all();
    }

    // Waits until a buffer goes back to the core, for at most a frame at 30 fps or until
    // `deadline`.
    void waitForReturnedBuffer(std::chrono::steady_clock::time_point deadline) {
        std::unique_lock lock(returnedLock_);
        const uint64_t seen = returnedCount_;
        const auto until = std::min(deadline, std::chrono::steady_clock::now() + std::chrono::milliseconds(34));
        returned_.wait_until(lock, until, [&] { return returnedCount_ != seen; });
    }

    bool isClosed() {
        std::lock_guard lock(lock_);
        return closed_;
    }

    // Progress log: the 1st, 2nd, 5th, 10th, 30th and then every 300th event of each kind.
    void progress(std::atomic<uint32_t>& counter, const char* what, uint32_t buffers) {
        uint32_t n = ++counter;
        if (n == 1 || n == 2 || n == 5 || n == 10 || n == 30 || n % 300 == 0) {
            // Buffers held by the HAL per stream: a stream whose count only grows is leaking.
            std::string held;
            {
                std::lock_guard lock(lock_);
                std::map<int, int> perStream;
                for (const auto& [handle, inflight] : inflight_) ++perStream[inflight->original.streamId];
                for (const auto& [stream, count] : perStream) {
                    held += " " + std::to_string(stream) + ":" + std::to_string(count);
                }
            }
            ALOGI("camera %d: %s #%u (%u buffers); requests %u, results %u, shutters %u; held%s", id_,
                  what, n, buffers, requests_.load(), results_.load(), shutters_.load(),
                  held.empty() ? " none" : held.c_str());
        }
    }

    void notify(const camera3_notify_msg_t* m) {
        std::vector<NotifyMsg> msgs(1);
        NotifyMsg& out = msgs[0];
        memset(&out, 0, sizeof(out));
        out.type = m->type;
        if (m->type == CAMERA3_MSG_ERROR) {
            out.msg.error.frameNumber = m->message.error.frame_number;
            out.msg.error.errorStreamId = -1;
            if (m->message.error.error_stream != nullptr) {
                std::lock_guard lock(lock_);
                if (anchor_ && m->message.error.error_stream == anchor_.get()) return;  // the adapter's own
                for (const auto& [id, entry] : streams_) {
                    if (&entry->stream == m->message.error.error_stream) out.msg.error.errorStreamId = id;
                }
            }
            out.msg.error.errorCode = m->message.error.error_code;
            if (out.msg.error.errorCode == CAMERA3_MSG_ERROR_BUFFER) {
                std::lock_guard lock(lock_);
                if (companionFrames_.count({out.msg.error.frameNumber, out.msg.error.errorStreamId}) != 0) {
                    return;  // a companion buffer: the HAL returns it with an error status
                }
            }
            ALOGW("camera %d: error %d frame %u stream %d", id_, out.msg.error.errorCode,
                  out.msg.error.frameNumber, out.msg.error.errorStreamId);
        } else if (m->type == CAMERA3_MSG_SHUTTER) {
            out.msg.shutter.frameNumber = m->message.shutter.frame_number;
            out.msg.shutter.timestamp = static_cast<int64_t>(m->message.shutter.timestamp);
            out.msg.shutter.readoutTimestamp = out.msg.shutter.timestamp;
            progress(shutters_, "shutter", 0);
        } else {
            ALOGW("camera %d: unknown notify type %d", id_, m->type);
            return;
        }
        callback_->notify(msgs);
    }

    static Session* self(const camera3_callback_ops_t* ops) {
        return static_cast<const Callbacks*>(ops)->session;
    }
    static void onResult(const camera3_callback_ops_t* ops, const camera3_capture_result_t* r) {
        self(ops)->result(r);
    }
    static void onNotify(const camera3_callback_ops_t* ops, const camera3_notify_msg_t* m) {
        self(ops)->notify(m);
    }
    // HAL buffer management (device 3.6) is not offered: the Samsung HAL is 3.5.
    static camera3_buffer_request_status_t onRequestBuffers(const camera3_callback_ops_t*, uint32_t,
                                                            const camera3_buffer_request_t*,
                                                            uint32_t* returned,
                                                            camera3_stream_buffer_ret_t*) {
        if (returned != nullptr) *returned = 0;
        return CAMERA3_BUF_REQ_FAILED_UNKNOWN;
    }
    static void onReturnBuffers(const camera3_callback_ops_t*, uint32_t,
                                const camera3_stream_buffer_t* const*) {}

    // The Samsung HAL keeps a CameraParameters extension in camera3_device_ops reserved[0]
    // (HAL3_camera_device_set_parameters(const camera3_device*, const char*)). Its first call
    // after open runs setParameters_vendor, which starts the HAL plugin loader thread: on the
    // seamless zoom camera 20 that loads the triple fusion UniPlugins and hands them to the
    // fusion wrapper, without which the first request fails.
    void setHalParameters(const std::string& params) {
        if (params.empty()) return;
        using SetParameters = int (*)(const camera3_device_t*, const char*);
        void* entry = device_->ops->reserved[0];
        if (entry == nullptr) {
            ALOGW("camera %d: the HAL has no set_parameters extension", id_);
            return;
        }
        int err = reinterpret_cast<SetParameters>(entry)(device_, params.c_str());
        ALOGI("camera %d: set_parameters \"%s\": %d", id_, params.c_str(), err);
    }

    struct Entry {
        const native_handle_t* raw = nullptr;
        buffer_handle_t imported = nullptr;
    };

    camera3_device_t* device_;
    const SessionOptions options_;
    const int id_;  // framework id
    const std::string halParams_;
    float lastZoom_ = 0.0f;  // the last zoom logged (processOne, one request at a time)
    // The anchor preview stream of a seamless zoom camera (addAnchor) and its buffers (lock_).
    std::unique_ptr<camera3_stream_t> anchor_;
    std::vector<AHardwareBuffer*> anchorBuffers_;
    std::vector<buffer_handle_t> anchorHandles_;
    std::vector<char> anchorBusy_;
    std::vector<uint64_t> anchorUsed_;  // when each anchor buffer was last handed to the HAL (takeAnchor)
    uint64_t anchorUseCount_ = 0;
    // The configuration has the anchor stream: every request but a RAW one carries an anchor
    // buffer (waitForAnchor), or fails. anchorFreed_ (on lock_): an anchor buffer came back.
    bool anchorConfigured_ = false;
    std::condition_variable anchorFreed_;
    static constexpr int kAnchorWaitMs = 1000;
    // Mirror YUV streams of a seamless zoom camera (configureStreams; lock_): kept out of the HAL,
    // filled with a copy of the primary stream's frame. mirrorFrames_: frame -> its mirror buffers.
    int32_t primaryYuv_ = -1;
    std::set<int32_t> mirrors_;
    std::map<uint32_t, std::vector<camera3_stream_buffer_t>> mirrorFrames_;
    // "hdr ... yuv": the gain of each YUV HDR burst frame in flight, for its result (lock_).
    std::map<uint32_t, float> hdrGains_;
    // "hdr ... yuv": the last still request and whether its burst is an HDR one (request thread).
    uint32_t lastStillFrame_ = UINT32_MAX - 1;
    uint32_t mfLastStill_ = UINT32_MAX - 1;  // the MF still test's last kept still request
    bool burstHdr_ = false;
    std::shared_ptr<IMicamDeviceCallback> callback_;
    Callbacks ops_ = {};
    std::mutex configureLock_;
    std::mutex lock_;  // streams_, cache_, inflight_, closed_, pendingSettings_
    std::mutex returnedLock_;  // returnedCount_
    std::condition_variable returned_;
    uint64_t returnedCount_ = 0;  // buffers given back to the core (bufferReturned)
    std::shared_ptr<MiMetadata> pendingSettings_;  // of a metadata-only request, for the next one
    std::atomic<int> afMode_{-1};  // android.control.afMode last sent to the HAL (resultCopy)
    std::atomic<int> activePhysical_{-1};  // the HAL's last activePhysicalId (resultCopy, logs)
    std::set<int> previewSet_;  // streams of the last request with more than one buffer
    std::set<std::pair<uint32_t, int>> companionFrames_;  // (frame, stream) of companion buffers
    bool closed_ = false;
    // The complete settings the HAL works with (lock_): the PREVIEW template under every entry the
    // core sent since the configuration, one-shot entries reset (processOne). Null until the first
    // request reached the HAL. resend_: the HAL last got one-shot entries, so the next request
    // carries state_ even when the core sends none ("repeat" would repeat the trigger).
    std::shared_ptr<MiMetadata> state_;
    bool resend_ = false;
    uint8_t steadyIntent_ = ANDROID_CONTROL_CAPTURE_INTENT_PREVIEW;  // last non-still intent
    std::atomic<uint32_t> requests_{0}, results_{0}, shutters_{0};  // progress log
    std::map<int32_t, std::unique_ptr<StreamEntry>> streams_;
    std::map<Key, Entry> cache_;  // node-based: the imported handle addresses stay valid
    std::unordered_map<const buffer_handle_t*, std::unique_ptr<InFlight>> inflight_;
};

// A logical camera made of two Samsung cameras opened side by side (config "logical"; the rear
// portrait: main 0 + ultra wide 2, docs/micam-portrait.md). The MIVI core configures the slave's
// streams with its physical camera id (rodin's DualBokeh mode: bokehSig 2 streams); they go to a
// second Session over the slave device, everything else to the master's. Each request is split
// by stream; the core sees one camera: the master's shutters and metadata, and from the slave
// only its buffers (and its own shutter and metadata for a request that had no master buffer).
class DualSession final : public IMicamDeviceSession {
public:
    DualSession(std::shared_ptr<IMicamDeviceCallback> callback, int slavePhysicalId)
        : callback_(std::move(callback)), slavePhysicalId_(slavePhysicalId) {}

    ~DualSession() override { close(); }

    // Proxy between a sub-session and the core: results and notifications are filtered by the
    // owner, buffer management goes straight through.
    class Proxy final : public IMicamDeviceCallback {
    public:
        Proxy(DualSession* owner, bool slave) : owner_(owner), slave_(slave) {}
        void detach() { owner_.store(nullptr); }
        void processCaptureResult(const std::vector<CaptureResult>& results) override {
            if (DualSession* o = owner_.load()) o->onResults(slave_, results);
        }
        void notify(const std::vector<NotifyMsg>& msgs) override {
            if (DualSession* o = owner_.load()) o->onNotify(slave_, msgs);
        }
        void requestStreamBuffers(
                const std::vector<BufferRequest>& requests,
                std::function<void(BufferRequestStatus, const std::vector<StreamBufferRet>&)> done) override {
            DualSession* o = owner_.load();
            if (o == nullptr) {
                done(BufferRequestStatus::FAILED_UNKNOWN, {});
                return;
            }
            o->callback_->requestStreamBuffers(requests, std::move(done));
        }
        void returnStreamBuffers(const std::vector<StreamBuffer>& buffers) override {
            if (DualSession* o = owner_.load()) o->callback_->returnStreamBuffers(buffers);
        }

    private:
        std::atomic<DualSession*> owner_;
        const bool slave_;
    };

    void attach(std::shared_ptr<IMicamDeviceSession> master, std::shared_ptr<IMicamDeviceSession> slave,
                std::shared_ptr<Proxy> masterProxy, std::shared_ptr<Proxy> slaveProxy) {
        master_ = std::move(master);
        slave_ = std::move(slave);
        masterProxy_ = std::move(masterProxy);
        slaveProxy_ = std::move(slaveProxy);
    }

    int constructDefaultRequestSettings(RequestTemplate type, std::shared_ptr<MiMetadata>& settings) override {
        return master_->constructDefaultRequestSettings(type, settings);
    }

    int configureStreams(const StreamConfiguration& config, HalStreamConfiguration& halConfig) override {
        halConfig.streams.clear();
        StreamConfiguration masterConfig, slaveConfig;
        for (StreamConfiguration* c : {&masterConfig, &slaveConfig}) {
            c->operationMode = config.operationMode;
            c->reserved28 = config.reserved28;
            c->sessionParams = config.sessionParams;
            c->streamConfigCounter = config.streamConfigCounter;
            c->multiResolutionInputImage = config.multiResolutionInputImage;
        }
        std::set<int32_t> slaveStreams;
        for (const Stream& s : config.streams) {
            Stream own = s;
            own.physicalCameraId = -1;  // each sub-session is a plain camera
            if (s.physicalCameraId == slavePhysicalId_) {
                slaveConfig.streams.push_back(own);
                slaveStreams.insert(s.id);
            } else {
                masterConfig.streams.push_back(own);
            }
        }
        HalStreamConfiguration masterHal, slaveHal;
        int status = master_->configureStreams(masterConfig, masterHal);
        if (status != OK) return status;
        if (!slaveConfig.streams.empty()) {
            status = slave_->configureStreams(slaveConfig, slaveHal);
            if (status != OK) return status;
        }
        {
            std::lock_guard lock(lock_);
            slaveStreams_ = slaveStreams;
            frames_.clear();
        }
        // In the core's order, with its physical camera ids.
        std::map<int32_t, HalStream> byId;
        for (const HalStream& h : masterHal.streams) byId[h.id] = h;
        for (const HalStream& h : slaveHal.streams) byId[h.id] = h;
        for (const Stream& s : config.streams) {
            auto it = byId.find(s.id);
            if (it == byId.end()) return INTERNAL_ERROR;
            HalStream h = it->second;
            h.physicalCameraId = s.physicalCameraId;
            halConfig.streams.push_back(h);
        }
        ALOGI("logical camera: %zu streams on the master, %zu on the slave (physical %d)",
              masterConfig.streams.size(), slaveConfig.streams.size(), slavePhysicalId_);
        return OK;
    }

    int processCaptureRequest(const std::vector<CaptureRequest>& requests,
                              const std::vector<BufferCache>& cachesToRemove,
                              uint32_t& numRequestProcessed) override {
        numRequestProcessed = 0;
        std::vector<BufferCache> masterCaches, slaveCaches;
        std::set<int32_t> slaveStreams;
        {
            std::lock_guard lock(lock_);
            slaveStreams = slaveStreams_;
        }
        for (const BufferCache& c : cachesToRemove) {
            (slaveStreams.count(c.streamId) != 0 ? slaveCaches : masterCaches).push_back(c);
        }
        bool cachesSent = false;
        for (const CaptureRequest& request : requests) {
            CaptureRequest masterRequest = request, slaveRequest = request;
            masterRequest.outputBuffers.clear();
            slaveRequest.outputBuffers.clear();
            slaveRequest.inputBuffer = StreamBuffer{};
            slaveRequest.inputBuffer.streamId = -1;
            slaveRequest.inputBuffer.acquireFence = -1;
            slaveRequest.inputBuffer.releaseFence = -1;
            slaveRequest.physicalCameraSettings.clear();
            masterRequest.physicalCameraSettings.clear();
            for (const PhysicalCameraSetting& p : request.physicalCameraSettings) {
                if (p.physicalCameraId == slavePhysicalId_ && p.settings) slaveRequest.settings = p.settings;
            }
            for (const StreamBuffer& b : request.outputBuffers) {
                (slaveStreams.count(b.streamId) != 0 ? slaveRequest : masterRequest).outputBuffers.push_back(b);
            }
            const bool metadataOnly = request.outputBuffers.empty() && request.inputBuffer.streamId < 0;
            const bool toMaster = metadataOnly || !masterRequest.outputBuffers.empty() ||
                                  request.inputBuffer.streamId >= 0;
            const bool toSlave = metadataOnly || !slaveRequest.outputBuffers.empty();
            {
                std::lock_guard lock(lock_);
                Parts& parts = frames_[request.frameNumber];
                parts.master = toMaster;
                parts.slaveStreams.clear();
                for (const StreamBuffer& b : slaveRequest.outputBuffers) parts.slaveStreams.insert(b.streamId);
                while (frames_.size() > 512) frames_.erase(frames_.begin());
            }
            uint32_t done = 0;
            if (toMaster) {
                int status = master_->processCaptureRequest({masterRequest}, cachesSent ? std::vector<BufferCache>{}
                                                                                        : masterCaches, done);
                if (status != OK) return status;
            }
            if (toSlave) {
                done = 0;
                int status = slave_->processCaptureRequest({slaveRequest}, cachesSent ? std::vector<BufferCache>{}
                                                                                      : slaveCaches, done);
                if (status != OK) {
                    ALOGE("logical camera: frame %u: slave request failed (%d)", request.frameNumber, status);
                    if (!toMaster) return status;
                }
            }
            cachesSent = true;
            ++numRequestProcessed;
        }
        return OK;
    }

    int flush() override {
        int status = master_ ? master_->flush() : OK;
        if (slave_) slave_->flush();
        return status;
    }

    int close() override {
        if (masterProxy_) masterProxy_->detach();
        if (slaveProxy_) slaveProxy_->detach();
        if (master_) master_->close();
        if (slave_) slave_->close();
        return OK;
    }

    int signalStreamFlush(const std::vector<int>& streamIds, uint32_t counter) override {
        std::vector<int> masterIds, slaveIds;
        {
            std::lock_guard lock(lock_);
            for (int id : streamIds) (slaveStreams_.count(id) != 0 ? slaveIds : masterIds).push_back(id);
        }
        if (!masterIds.empty()) master_->signalStreamFlush(masterIds, counter);
        if (!slaveIds.empty()) slave_->signalStreamFlush(slaveIds, counter);
        return OK;
    }

    int isReconfigurationRequired(const std::shared_ptr<MiMetadata>& oldParams,
                                  const std::shared_ptr<MiMetadata>& newParams, bool& required) override {
        return master_->isReconfigurationRequired(oldParams, newParams, required);
    }

    int switchToOffline(const std::vector<int>&, CameraOfflineSessionInfo&,
                        std::shared_ptr<IMicamOfflineSession>& session) override {
        session.reset();
        return OPERATION_NOT_SUPPORTED;
    }

    int repeatingRequestEnd(int, const std::vector<int>&) override { return OK; }

private:
    struct Parts {
        bool master = false;
        std::set<int32_t> slaveStreams;
    };

    // Whether the frame had master buffers (the master then speaks for it), and its slave streams.
    bool masterFrame(uint32_t frame, std::set<int32_t>* slaveStreams) {
        std::lock_guard lock(lock_);
        auto it = frames_.find(frame);
        if (it == frames_.end()) return false;
        if (slaveStreams != nullptr) *slaveStreams = it->second.slaveStreams;
        return it->second.master;
    }

    void onResults(bool slave, const std::vector<CaptureResult>& results) {
        if (!slave) {
            callback_->processCaptureResult(results);
            return;
        }
        std::vector<CaptureResult> out;
        for (const CaptureResult& r : results) {
            if (!masterFrame(r.frameNumber, nullptr)) {
                out.push_back(r);
                continue;
            }
            if (r.outputBuffers.empty()) continue;  // the master's metadata speaks for the frame
            CaptureResult buffers;
            buffers.frameNumber = r.frameNumber;
            buffers.outputBuffers = r.outputBuffers;
            buffers.inputBuffer = StreamBuffer{};
            buffers.inputBuffer.streamId = -1;
            buffers.inputBuffer.acquireFence = -1;
            buffers.inputBuffer.releaseFence = -1;
            buffers.partialResult = 0;
            out.push_back(std::move(buffers));
        }
        if (!out.empty()) callback_->processCaptureResult(out);
    }

    void onNotify(bool slave, const std::vector<NotifyMsg>& msgs) {
        if (!slave) {
            callback_->notify(msgs);
            return;
        }
        std::vector<NotifyMsg> out;
        for (const NotifyMsg& m : msgs) {
            const uint32_t frame = m.type == CAMERA3_MSG_SHUTTER ? m.msg.shutter.frameNumber : m.msg.error.frameNumber;
            std::set<int32_t> streams;
            if (m.type != CAMERA3_MSG_ERROR && m.type != CAMERA3_MSG_SHUTTER) continue;
            if (m.type == CAMERA3_MSG_ERROR && m.msg.error.errorCode == CAMERA3_MSG_ERROR_DEVICE) {
                out.push_back(m);
                continue;
            }
            if (!masterFrame(frame, &streams)) {
                out.push_back(m);
                continue;
            }
            if (m.type == CAMERA3_MSG_SHUTTER) continue;
            switch (m.msg.error.errorCode) {
                case CAMERA3_MSG_ERROR_BUFFER:
                    out.push_back(m);
                    break;
                case CAMERA3_MSG_ERROR_REQUEST:  // the slave's buffers failed, the frame did not
                    for (int32_t stream : streams) {
                        NotifyMsg e = m;
                        e.msg.error.errorStreamId = stream;
                        e.msg.error.errorCode = CAMERA3_MSG_ERROR_BUFFER;
                        out.push_back(e);
                    }
                    ALOGW("logical camera: frame %u: slave request error, %zu buffers lost", frame, streams.size());
                    break;
                default:  // ERROR_RESULT: the master's metadata stands
                    break;
            }
        }
        if (!out.empty()) callback_->notify(out);
    }

    std::shared_ptr<IMicamDeviceCallback> callback_;
    const int slavePhysicalId_;
    std::shared_ptr<IMicamDeviceSession> master_, slave_;
    std::shared_ptr<Proxy> masterProxy_, slaveProxy_;
    std::mutex lock_;  // slaveStreams_, frames_
    std::set<int32_t> slaveStreams_;
    std::map<uint32_t, Parts> frames_;
};

}  // namespace

std::shared_ptr<IMicamDeviceSession> openDualSession(camera_module_t* module, const SessionOptions& master,
                                                     const SessionOptions& slave, int slavePhysicalId,
                                                     const std::shared_ptr<IMicamDeviceCallback>& callback,
                                                     int* status) {
    *status = OK;
    if (!callback) {
        *status = ILLEGAL_ARGUMENT;
        return nullptr;
    }
    auto dual = std::make_shared<DualSession>(callback, slavePhysicalId);
    auto masterProxy = std::make_shared<DualSession::Proxy>(dual.get(), false);
    auto slaveProxy = std::make_shared<DualSession::Proxy>(dual.get(), true);
    auto masterSession = openSession(module, master, masterProxy, status);
    if (!masterSession) return nullptr;
    auto slaveSession = openSession(module, slave, slaveProxy, status);
    if (!slaveSession) {
        ALOGE("logical camera: slave camera %d (physical %d) did not open (%d)", slave.halId, slavePhysicalId,
              *status);
        masterProxy->detach();
        masterSession->close();
        return nullptr;
    }
    dual->attach(std::move(masterSession), std::move(slaveSession), std::move(masterProxy), std::move(slaveProxy));
    ALOGI("logical camera: master %d (physical %d), slave %d (physical %d)", master.halId, master.frameworkId,
          slave.halId, slavePhysicalId);
    return dual;
}

void toCameraStreams(const StreamConfiguration& config, std::vector<camera_stream_t>& streams,
                     std::vector<std::string>& strings) {
    strings.clear();
    strings.reserve(config.streams.size());
    for (const Stream& s : config.streams) strings.push_back(physicalId(s.physicalCameraId));
    streams.clear();
    for (size_t i = 0; i < config.streams.size(); ++i) {
        const Stream& s = config.streams[i];
        camera_stream_t c = {};
        c.stream_type = s.streamType;
        c.width = s.width;
        c.height = s.height;
        c.format = s.format;
        c.usage = static_cast<uint32_t>(s.usage);
        c.data_space = toLegacyDataspace(s.dataSpace);
        c.rotation = s.rotation;
        c.physical_camera_id = strings[i].c_str();
        streams.push_back(c);
    }
}

uint32_t toHalOperationMode(int32_t mode) {
    if (mode >= 0 && mode < CAMERA3_VENDOR_STREAM_CONFIGURATION_MODE_START) {
        return static_cast<uint32_t>(mode);
    }
    return CAMERA3_STREAM_CONFIGURATION_NORMAL_MODE;
}

std::shared_ptr<IMicamDeviceSession> openSession(camera_module_t* module, const SessionOptions& options,
                                                 const std::shared_ptr<IMicamDeviceCallback>& callback,
                                                 int* status) {
    *status = OK;
    if (!callback) {
        *status = ILLEGAL_ARGUMENT;
        return nullptr;
    }
    const int id = options.halId;
    std::string name = std::to_string(id);
    hw_device_t* hw = nullptr;
    int err = module->common.methods->open(&module->common, name.c_str(), &hw);
    if (err != 0 || hw == nullptr) {
        ALOGE("camera %d: open: %d", id, err);
        *status = toStatus(err);
        return nullptr;
    }
    auto* device = reinterpret_cast<camera3_device_t*>(hw);
    if (device->common.version < CAMERA_DEVICE_API_VERSION_3_2) {
        ALOGE("camera %d: device API 0x%x is too old", id, device->common.version);
        device->common.close(&device->common);
        *status = ILLEGAL_ARGUMENT;
        return nullptr;
    }
    auto session = std::make_shared<Session>(device, options, callback);
    err = session->initialize();
    if (err != 0) {
        ALOGE("camera %d: initialize: %d", id, err);
        session->close();
        *status = toStatus(err);
        return nullptr;
    }
    ALOGI("camera %d: session open as camera %d (device API 0x%x)", id, options.frameworkId, device->common.version);
    return session;
}

}  // namespace hyos::micam

// For the fusion UniPlugins in the same process (modules/exynos990/camera/fusion, which look it up
// with dlsym): the Samsung zoom ratio of the last request of camera 20, 0 before any.
extern "C" __attribute__((visibility("default"))) float hyos_micam_fusion_zoom() {
    return hyos::micam::gFusionZoom.load(std::memory_order_relaxed);
}

// For the MIVI service scaler (service/scaler.cpp): the zoom to crop from the centre of the buffer
// whose DMA-BUF is `fd` (the seamless zoom camera's request past the HAL crop), 1 for any other.
extern "C" __attribute__((visibility("default"))) float hyos_micam_fusion_crop(int fd) {
    // Debug: with this file present (only the device test kit creates it) nothing is cropped past
    // the HAL crop, to see whether the Samsung HAL zooms past 8x on its own. Checked once a second.
    static std::atomic<int64_t> checkedAt{0};
    static std::atomic<bool> noCrop{false};
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count();
    if (checkedAt.exchange(now) != now) {
        const bool off = access("/data/local/tmp/hyos-micam/fusion.nocrop", F_OK) == 0;
        if (noCrop.exchange(off) != off) ALOGI("fusion crop past the HAL crop %s (debug file)", off ? "off" : "on");
    }
    if (noCrop.load()) return 1.0f;
    const uint64_t inode = hyos::micam::inodeOf(fd);
    if (inode == 0) return 1.0f;
    std::lock_guard lock(hyos::micam::gCropLock);
    auto it = hyos::micam::gCropByInode.find(inode);
    return it != hyos::micam::gCropByInode.end() ? it->second : 1.0f;
}

// For the MIVI service scaler (service/scaler.cpp): copies the preview the ISP wrote for the frame of
// the core buffer whose DMA-BUF is `fd` (the anchor of that request, see markAnchor) into a semi-planar
// 4:2:0 buffer of `width` x `height` (luma `y`, interleaved chroma `uv`, both `stride` bytes a row; V-U
// order unless `uFirst`). The copy runs on the MSCL when `hw` describes the destination for it (a
// hyos::mscl::Frame of the same build, from the scaler's hardwareFrame) and both chroma orders are V-U;
// on the CPU otherwise (the anchor is not cached: about 5-7 ms there, 23/12/2026). 0 when copied; -1
// when there is no ready anchor of that size for the frame (the scaler then scales the frame itself).
// /data/vendor/camera/hyos_preview_scale keeps the scaling (checked once a second).
extern "C" __attribute__((visibility("default"))) int hyos_micam_anchor_copy(int fd, uint32_t width, uint32_t height,
                                                                            uint8_t* y, uint8_t* uv, int stride,
                                                                            int uFirst, const void* hw) {
    using namespace hyos::micam;
    static std::atomic<int64_t> checkedAt{0};
    static std::atomic<bool> scale{false};
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count();
    if (checkedAt.exchange(now) != now) {
        const bool off = access("/data/vendor/camera/hyos_preview_scale", F_OK) == 0;
        if (scale.exchange(off) != off) ALOGI("preview from the ISP anchor %s (switch file)", off ? "off" : "on");
    }
    if (scale.load() || y == nullptr || uv == nullptr || stride < static_cast<int>(width) || (width & 1) ||
        (height & 1)) {
        return -1;
    }
    const uint64_t inode = inodeOf(fd);
    if (inode == 0) return -1;
    AHardwareBuffer* buffer = nullptr;
    AnchorState a;  // a copy of the pinned buffer's mapping
    {
        std::lock_guard lock(gAnchorLock);
        // Why a frame is scaled instead, counted and logged every 300 calls.
        static int calls = 0, noSource = 0, noState = 0, otherFrame = 0, notReady = 0;
        if (++calls % 300 == 0)
            ALOGI("preview anchor: %d calls, no anchor for the buffer %d, dropped %d, reused %d, not back yet %d", calls,
                  noSource, noState, otherFrame, notReady);
        auto source = gAnchorBySource.find(inode);
        if (source == gAnchorBySource.end()) {
            ++noSource;
            return -1;
        }
        auto state = gAnchorStates.find(source->second.first);
        if (state == gAnchorStates.end() || state->second.frame != source->second.second || !state->second.ready) {
            if (state == gAnchorStates.end())
                ++noState;
            else if (state->second.frame != source->second.second)
                ++otherFrame;
            else
                ++notReady;
            if (notReady + otherFrame + noState <= 4)
                ALOGI("preview anchor of frame %u (anchor at frame %u, %s): scaled", source->second.second,
                      state == gAnchorStates.end() ? 0 : state->second.frame,
                      state != gAnchorStates.end() && state->second.ready ? "ready" : "not ready");
            return -1;
        }
        if (state->second.y == nullptr || state->second.width != width || state->second.height != height) {
            static int other = 0;
            if (other++ < 4)
                ALOGI("preview anchor %ux%u (%s) for a %ux%u preview: scaled", state->second.width, state->second.height,
                      state->second.y != nullptr ? "mapped" : "not mapped", width, height);
            return -1;
        }
        buffer = source->second.first;
        ++state->second.pins;
        a = state->second;  // the mapping, stable while pinned
    }
    const auto start = std::chrono::steady_clock::now();
    const bool dstVuOrder = uFirst == 0;
    // The MSCL: the anchor's two DMA-BUFs (NV21M) into the destination as described by the scaler,
    // 1:1. Its frames label a single-buffer destination NV21 whatever its order, so only V-U to V-U.
    bool hardware = false;
    if (hw != nullptr && a.vuOrder && dstVuOrder && !hyos::mscl::softwareForced()) {
        hyos::mscl::Frame src;
        src.stride = a.yStride;
        src.rows = height;
        src.fd[0] = a.syncFd[0];
        if (a.syncFd[1] >= 0) {
            src.format = hyos::mscl::Format::kNv21M;
            src.fd[1] = a.syncFd[1];
        } else {
            src.format = hyos::mscl::Format::kNv21;
            src.rows = static_cast<uint32_t>((a.uv - a.y) / a.yStride);
        }
        src.rect = {0, 0, width, height};
        hyos::mscl::Frame dst = *static_cast<const hyos::mscl::Frame*>(hw);
        dst.rect = {0, 0, width, height};
        hardware = a.uvStride == a.yStride && hyos::mscl::scale(src, dst, 200);
        static std::atomic<int> refused{0};
        if (!hardware && refused++ < 4) ALOGI("preview anchor: MSCL copy refused, CPU copy");
    }
    if (hardware) {
        {
            std::lock_guard lock(gAnchorLock);
            auto state = gAnchorStates.find(buffer);
            if (state != gAnchorStates.end()) --state->second.pins;
            gAnchorUnpinned.notify_all();
        }
        static std::atomic<int64_t> hwUs{0};
        static std::atomic<int> hwCopies{0};
        const int64_t total = hwUs += std::chrono::duration_cast<std::chrono::microseconds>(
                                             std::chrono::steady_clock::now() - start).count();
        const int n = ++hwCopies;
        if (n == 1) ALOGI("preview from the ISP anchor: %ux%u on the MSCL", width, height);
        if (n % 120 == 0) {
            hwUs -= total;
            ALOGI("preview from the ISP anchor: %" PRId64 " us per MSCL copy (last 120)", total / 120);
        }
        return 0;
    }
    // The ISP wrote the buffer: invalidate the CPU cache over it before reading.
    for (int fd : a.syncFd) {
        if (fd < 0) continue;
        dma_buf_sync sync{DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ};
        ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    }
    for (uint32_t row = 0; row < height; ++row)
        memcpy(y + static_cast<size_t>(row) * stride, a.y + static_cast<size_t>(row) * a.yStride, width);
    for (uint32_t row = 0; row < height / 2; ++row) {
        uint8_t* d = uv + static_cast<size_t>(row) * stride;
        const uint8_t* s = a.uv + static_cast<size_t>(row) * a.uvStride;
        if (a.vuOrder == dstVuOrder) {
            memcpy(d, s, width);
        } else {
            for (uint32_t x = 0; x < width; x += 2) {
                d[x] = s[x + 1];
                d[x + 1] = s[x];
            }
        }
    }
    for (int fd : a.syncFd) {
        if (fd < 0) continue;
        dma_buf_sync sync{DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ};
        ioctl(fd, DMA_BUF_IOCTL_SYNC, &sync);
    }
    {
        std::lock_guard lock(gAnchorLock);
        auto state = gAnchorStates.find(buffer);
        if (state != gAnchorStates.end()) --state->second.pins;
        gAnchorUnpinned.notify_all();
    }
    static std::atomic<int> logged{0};
    if (logged++ == 0)
        ALOGI("preview from the ISP anchor: %ux%u, %s chroma, into %s", width, height, a.vuOrder ? "V-U" : "U-V",
              dstVuOrder ? "V-U" : "U-V");
    const bool ok = true;
    if (ok) {
        static std::atomic<int64_t> totalUs{0};
        static std::atomic<int> copies{0};
        const int64_t us = std::chrono::duration_cast<std::chrono::microseconds>(
                                   std::chrono::steady_clock::now() - start).count();
        const int64_t total = totalUs += us;
        if (++copies % 120 == 0) {
            totalUs -= total;
            ALOGI("preview from the ISP anchor: %" PRId64 " us per copy (last 120)", total / 120);
        }
    }
    return ok ? 0 : -1;
}
