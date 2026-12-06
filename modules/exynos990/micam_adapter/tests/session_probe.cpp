// HyOS990: device probe of the Exynos MIVI adapter sessions (plan step 4), without the MIVI core:
// it opens a camera through our adapter (getAdapterProviderInstance), configures one YUV output
// stream, allocates its buffers with AHardwareBuffer, runs a preview-like request loop and checks
// shutters, results and returned buffers. Optionally writes the last frame (planes as they are)
// for a visual check.
// Usage: hyos_micam_probe [--camera ID] [--frames N] [--size WxH] [--dump FILE]
// By At30c, GPL-3.0-or-later.
#define LOG_TAG "HyosMicamProbe"

#include <android/hardware_buffer.h>
#include <cutils/native_handle.h>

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
};

class Callback final : public IMicamDeviceCallback {
public:
    void processCaptureResult(const std::vector<CaptureResult>& results) override {
        std::lock_guard lock(lock_);
        for (const auto& r : results) {
            if (r.result && !r.result->isEmpty()) ++metadata;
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
    FILE* f = fopen(path, "we");
    if (f != nullptr) {
        // I420-like layout: Y rows, then U and V subsampled, read through the plane strides.
        for (uint32_t y = 0; y < d.height; ++y) {
            fwrite(static_cast<uint8_t*>(planes.planes[0].data) + y * planes.planes[0].rowStride, 1,
                   d.width, f);
        }
        for (int p = 1; p <= 2; ++p) {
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
    auto callback = std::make_shared<Callback>();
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

    StreamConfiguration config;
    Stream s = {};
    s.id = 0;
    s.streamType = 0;  // output
    s.width = o.width;
    s.height = o.height;
    s.format = HAL_PIXEL_FORMAT_YCbCr_420_888;
    s.usage = AHARDWAREBUFFER_USAGE_CPU_READ_OFTEN;
    s.dataSpace = HAL_DATASPACE_V0_JFIF;
    s.physicalCameraId = -1;
    s.groupId = -1;
    config.streams.push_back(s);
    config.operationMode = 0;
    config.streamConfigCounter = 1;
    HalStreamConfiguration halConfig;
    status = session->configureStreams(config, halConfig);
    if (status != OK || halConfig.streams.size() != 1) {
        printf("FAIL: configure %ux%u: %d\n", o.width, o.height, status);
        session->close();
        return 1;
    }
    const HalStream& hal = halConfig.streams[0];
    printf("stream %ux%u: format 0x%x, producer usage 0x%llx, max buffers %d\n", o.width, o.height,
           hal.overrideFormat, static_cast<unsigned long long>(hal.producerUsage), hal.maxBuffers);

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
        r.settings = r.frameNumber == 0 ? settings : nullptr;  // later requests repeat the settings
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
    for (int i = 0; i < count && submitted < o.frames && ok; ++i) ok = submit(i + 1);
    while (ok && completed < submitted) {
        uint64_t id = callback->take(3000);
        if (id == 0) {
            printf("FAIL: no buffer back after 3 s (%d of %d)\n", completed, submitted);
            ok = false;
            break;
        }
        ++completed;
        if (completed == o.frames && o.dump != nullptr) dumpFrame(buffers[id - 1], o.dump);
        if (submitted < o.frames) ok = submit(id);
    }
    session->flush();
    session->close();
    for (auto* b : buffers) AHardwareBuffer_release(b);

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
        } else {
            fprintf(stderr, "unknown option %s\n", option.c_str());
            return 2;
        }
    }
    if (argc % 2 == 0 || o.frames < 1) {
        fprintf(stderr, "usage: %s [--camera ID] [--frames N] [--size WxH] [--dump FILE]\n", argv[0]);
        return 2;
    }
    setvbuf(stdout, nullptr, _IOLBF, 0);
    return run(o);
}
