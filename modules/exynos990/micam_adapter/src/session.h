// HyOS990: MIVI device session of the Exynos adapter over a Samsung camera3 device (plan step 4).
// By At30c, GPL-3.0-or-later.
#pragma once

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <hardware/camera3.h>
#include <hardware/camera_common.h>

#include "micam_adapter/abi.h"

namespace hyos::micam {

// Converts micam streams to camera_stream_t (for is_stream_combination_supported). The strings
// array keeps the physical camera ids alive.
void toCameraStreams(const ::micam::StreamConfiguration& config,
                     std::vector<camera_stream_t>& streams, std::vector<std::string>& strings);

// Operation mode handed to the Samsung HAL: standard modes as they are, Xiaomi vendor modes
// (0x8000 and up) as NORMAL.
uint32_t toHalOperationMode(int32_t mode);

struct SessionOptions {
    int halId = 0;        // Samsung camera id
    int frameworkId = 0;  // the id the framework knows the camera by (activePhysicalId, logs)
    std::string halParams;  // Samsung set_parameters string after each configuration (may be empty)
    // Seamless zoom camera (config "fusion"): 0 = none. The app zoom up to fusionAppMax goes to
    // the HAL as the Samsung zoom ratio with the crop region capped at fusionHalMax.
    float fusionHalMax = 0.0f;
    float fusionAppMax = 0.0f;
    int32_t activeWidth = 0, activeHeight = 0;  // android.sensor.info.activeArraySize
    // Config "result"/"derive": entries the MIVI RAW plugins read from the frame result (the
    // result carrying android.sensor.exposureTime); docs/micam-raw-plugins.md.
    struct ResultValue {
        uint32_t tag = 0;
        int type = 0;
        std::vector<uint8_t> data;
        size_t count = 0;
    };
    struct ResultDerive {
        uint32_t tag = 0;
        int type = 0;
        uint32_t source = 0;
        double factor = 1.0;
    };
    std::vector<ResultValue> resultValues;
    std::vector<ResultDerive> resultDerives;
    // A logical camera (seamless zoom 20): the "result"/"derive" entries of each physical camera,
    // by Samsung id, used instead when the HAL names it in android.logicalMultiCamera.activePhysicalId
    // (the lens shading map of the lens that took the frame).
    struct PhysicalResults {
        std::vector<ResultValue> values;
        std::vector<ResultDerive> derives;
    };
    std::map<int, PhysicalResults> physicalResults;
    // Config "night": low-light detection in the frame results (tags 0 = off). The state is shared
    // by the sessions of one camera, so a reopened camera keeps its last scene.
    struct Night {
        double enter = 0.0;
        int32_t captureMs = 0;
        uint32_t sceneTag = 0;     // xiaomi.ai.misd.NonSemanticScene
        uint32_t expTimeTag = 0;   // xiaomi.ai.misd.SuperNightCaptureExpTime
        uint32_t checkerTag = 0;   // xiaomi.supernight.checker (0 = not declared)
        int32_t frames = 0;
        int32_t ev[8] = {};
        std::shared_ptr<std::atomic<bool>> dark;
        // Config "nightexp" (gain 0 = off): manual exposure for the burst frames, from the last
        // auto-exposed frame (exposure ns and ISO, kept per camera like `dark`).
        double expGain = 0.0;
        double expMaxMs = 0.0;
        int32_t expMaxIso = 0;
        std::shared_ptr<std::atomic<int64_t>> autoExposureNs;
        std::shared_ptr<std::atomic<int32_t>> autoIso;
    };
    Night night;
    // Config "rawscale": RAW16 frames rewritten as min(v × mul + add, max) (mul 0 = off).
    struct RawScale {
        int mul = 0;
        int add = 0;
        int max = 0;
    };
    RawScale rawScale;
};

// Opens the camera of the module and initializes it. nullptr with *status set on failure.
std::shared_ptr<::micam::IMicamDeviceSession> openSession(
        camera_module_t* module, const SessionOptions& options,
        const std::shared_ptr<::micam::IMicamDeviceCallback>& callback, int* status);

}  // namespace hyos::micam
