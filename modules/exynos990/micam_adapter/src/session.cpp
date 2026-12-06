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

#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>

#include "log.h"

#include <system/camera_metadata.h>
#include <system/graphics.h>

#include "gralloc.h"
#include "metadata.h"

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
std::shared_ptr<MiMetadata> resultCopy(const camera_metadata_t* meta, int cameraId, int afMode) {
    if (meta == nullptr) return std::make_shared<MiMetadata>(Metadata::create(nullptr));
    camera_metadata_ro_entry_t e;
    const bool hasId = find_camera_metadata_ro_entry(meta, ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, &e) == 0;
    const bool needAfMode = afMode >= 0 && find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AF_STATE, &e) == 0 &&
                            find_camera_metadata_ro_entry(meta, ANDROID_CONTROL_AF_MODE, &e) != 0;
    if (hasId && !needAfMode) {
        return std::make_shared<MiMetadata>(Metadata::create(clone_camera_metadata(meta)));
    }
    Metadata own(clone_camera_metadata(meta));
    if (!hasId) {
        std::string id = std::to_string(cameraId);
        own.update(ANDROID_LOGICAL_MULTI_CAMERA_ACTIVE_PHYSICAL_ID, id.data(), TYPE_BYTE, id.size() + 1);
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
    bool configured = false;  // known to the HAL (part of a configuration that succeeded)
};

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
    Session(camera3_device_t* device, int id, std::shared_ptr<IMicamDeviceCallback> callback)
        : device_(device), id_(id), callback_(std::move(callback)) {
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
                        old.height != s.height || old.format != s.format) {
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
                    entry->stream.format = s.format;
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
        camera3_stream_configuration_t hal = {};
        hal.num_streams = static_cast<uint32_t>(streams.size());
        hal.streams = streams.data();
        hal.operation_mode = toHalOperationMode(config.operationMode);
        const std::shared_ptr<MiMetadata> sessionParams = withRecordingFps(config, id_);
        hal.session_parameters = sessionParams ? settingsOf(sessionParams) : settingsOf(config.sessionParams);
        int err = device_->ops->configure_streams(device_, &hal);
        std::lock_guard lock(lock_);
        if (err != 0) {
            ALOGE("camera %d: configure_streams (%u streams, mode 0x%x): %d", id_, hal.num_streams,
                  hal.operation_mode, err);
            putBack(next);
            return toStatus(err);
        }
        // Streams left out of the new configuration are gone: drop their buffers.
        for (auto& [id, entry] : streams_) dropStreamBuffers(id);
        streams_ = std::move(next);
        for (auto& [id, entry] : streams_) entry->configured = true;
        for (const Stream& s : config.streams) {
            const StreamEntry& e = *streams_.at(s.id);
            HalStream h = {};
            h.id = s.id;
            h.overrideFormat = e.stream.format;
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
        return device_->ops->flush != nullptr ? toStatus(device_->ops->flush(device_)) : OK;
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
        if (device != nullptr) {
            int err = device->common.close(&device->common);
            ALOGI("camera %d: closed (%d)", id_, err);
        }
        std::lock_guard lock(lock_);
        for (auto& [key, cached] : cache_) freeBuffer(cached.imported);
        cache_.clear();
        for (auto& [handle, inflight] : inflight_) freeBuffer(inflight->owned);
        inflight_.clear();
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
    // before they go back to the core. Called with lock_ held, before takeBuffer.
    void stillChroma(const camera3_stream_buffer_t& b) {
        auto it = inflight_.find(b.buffer);
        if (it == inflight_.end() || !it->second->still || b.status != CAMERA3_BUFFER_STATUS_OK) return;
        if (b.release_fence >= 0) {
            struct pollfd p = {.fd = b.release_fence, .events = POLLIN, .revents = 0};
            while (poll(&p, 1, kFenceTimeoutMs) < 0 && errno == EINTR) {
            }
        }
        const bool ok = swapChroma(*b.buffer, b.stream->width, b.stream->height);
        static std::atomic<int> logged{0};
        if (!ok || logged++ < 2) {
            ALOGI("camera %d: still frame %ux%u: chroma %s", id_, b.stream->width, b.stream->height,
                  ok ? "swapped to NV12" : "not swapped (unknown layout)");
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
        if (merged) {
            const camera_metadata_t* own = hal.settings;
            hal.settings = settingsOf(merged);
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
        std::shared_ptr<MiMetadata> streaming;
        bool still = false;
        if (hal.settings != nullptr) {
            camera_metadata_ro_entry_t e;
            if (find_camera_metadata_ro_entry(hal.settings, ANDROID_CONTROL_CAPTURE_INTENT, &e) == 0 &&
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
            fetchBuffers(buffers);  // logs the refusal
            if (carried) {
                std::lock_guard lock(lock_);
                if (!pendingSettings_) pendingSettings_ = carried;
            }
            return INTERNAL_ERROR;
        }
        // Streams of the preview set missing from this request (the photo requests carry only
        // the full-size stream): with them out, the Samsung HAL turns off the ISP output of the
        // full-size stream (MCSC_PREVIEW_CALLBACK request 1 -> 0) and returns those buffers
        // unfilled after ~2 s, so the MIVI capture failed (05/12/2026). The adapter adds one
        // buffer of each missing stream, asked from the core, and gives it back when the HAL
        // returns it; the core never sees it in a result.
        std::vector<StreamBuffer> companions = companionBuffers(buffers);
        const size_t asked = buffers.size();
        buffers.insert(buffers.end(), companions.begin(), companions.end());
        outputs.resize(buffers.size());
        std::vector<camera3_stream_buffer_t*> registered;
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
            }
        }
        if (status != OK) {
            if (!companions.empty()) callback_->returnStreamBuffers(companions);
            return status;
        }
        hal.num_output_buffers = static_cast<uint32_t>(outputs.size());
        hal.output_buffers = outputs.data();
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
        int err = device_->ops->process_capture_request(device_, &hal);
        if (err == 0) progress(requests_, "request", hal.num_output_buffers);
        if (err != 0) {
            ALOGE("camera %d: process_capture_request frame %u: %d", id_, request.frameNumber, err);
            {
                std::lock_guard lock(lock_);
                for (auto* b : registered) unprepare(*b);
                for (const auto& c : companions) companionFrames_.erase({request.frameNumber, c.streamId});
                if (carried && !pendingSettings_) pendingSettings_ = carried;
            }
            if (!companions.empty()) callback_->returnStreamBuffers(companions);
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
        out.result = resultCopy(r->result, id_, afMode_.load());
        out.inputBuffer.streamId = -1;
        out.inputBuffer.acquireFence = -1;
        out.inputBuffer.releaseFence = -1;
        std::vector<int> fences;
        std::vector<StreamBuffer> giveBack;
        {
            std::lock_guard lock(lock_);
            for (uint32_t i = 0; i < r->num_output_buffers; ++i) {
                const camera3_stream_buffer_t& b = r->output_buffers[i];
                StreamBuffer sb;
                bool companion = false;
                stillChroma(b);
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
        }
        for (int fd : fences) consumeFence(fd);
        if (device_->common.version >= CAMERA_DEVICE_API_VERSION_3_5) {
            for (uint32_t i = 0; i < r->num_physcam_metadata; ++i) {
                PhysicalCameraMetadata p;
                p.physicalCameraId = atoi(r->physcam_ids[i]);
                p.metadata = wrapCopy(r->physcam_metadata[i]);
                out.physicalCameraMetadata.push_back(std::move(p));
            }
        }
        if (!giveBack.empty()) callback_->returnStreamBuffers(giveBack);
        // A result that only carried companion buffers is not the core's.
        if (r->result == nullptr && out.outputBuffers.empty() && r->input_buffer == nullptr &&
            r->num_physcam_metadata == 0 && !giveBack.empty()) {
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

    struct Entry {
        const native_handle_t* raw = nullptr;
        buffer_handle_t imported = nullptr;
    };

    camera3_device_t* device_;
    const int id_;
    std::shared_ptr<IMicamDeviceCallback> callback_;
    Callbacks ops_ = {};
    std::mutex configureLock_;
    std::mutex lock_;  // streams_, cache_, inflight_, closed_, pendingSettings_
    std::mutex returnedLock_;  // returnedCount_
    std::condition_variable returned_;
    uint64_t returnedCount_ = 0;  // buffers given back to the core (bufferReturned)
    std::shared_ptr<MiMetadata> pendingSettings_;  // of a metadata-only request, for the next one
    std::atomic<int> afMode_{-1};  // android.control.afMode last sent to the HAL (resultCopy)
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

}  // namespace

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

std::shared_ptr<IMicamDeviceSession> openSession(camera_module_t* module, int id,
                                                 const std::shared_ptr<IMicamDeviceCallback>& callback,
                                                 int* status) {
    *status = OK;
    if (!callback) {
        *status = ILLEGAL_ARGUMENT;
        return nullptr;
    }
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
    auto session = std::make_shared<Session>(device, id, callback);
    err = session->initialize();
    if (err != 0) {
        ALOGE("camera %d: initialize: %d", id, err);
        session->close();
        *status = toStatus(err);
        return nullptr;
    }
    ALOGI("camera %d: session open (device API 0x%x)", id, device->common.version);
    return session;
}

}  // namespace hyos::micam
