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
    // The Samsung "dynamic shot" request tags (samsung.android.control.dynamicShotHint and
    // dynamicShotDeviceInfo), for the ISP multi-frame still test (23/12/2026); 0 when not found.
    uint32_t dynamicShotHintTag = 0, dynamicShotInfoTag = 0;
    int dynamicShotHintType = -1, dynamicShotInfoType = -1;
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
        bool yuv = false;  // "nightexp ... yuv": the YUV photo burst, and the app is not told
        std::shared_ptr<std::atomic<int64_t>> autoExposureNs;
        std::shared_ptr<std::atomic<int32_t>> autoIso;
    };
    Night night;
    // Config "hdr" (statusTag 0 = off): the RAW HDR shot while the app's HDR is on.
    struct Hdr {
        uint32_t statusTag = 0;    // xiaomi.hdr.hdrChecker.status (request: 0 off, 1 auto, 2 on)
        bool statusInt32 = false;  // declared as int32 (the policy reads its first byte)
        uint32_t detectedTag = 0;  // xiaomi.hdr.hdrDetected (result)
        uint32_t checkerTag = 0;   // xiaomi.hdr.hdrChecker (result, 56 bytes)
        uint32_t rawTag = 0;       // xiaomi.hdr.raw.enabled (request of a RAW HDR burst frame)
        int32_t frames = 0;
        int32_t ev[6] = {};
        double compensationStep = 0;  // android.control.aeCompensationStep, in EV
        std::shared_ptr<std::atomic<int>> mode;  // the app's last HDR mode
        bool yuv = false;      // "hdr ... yuv": the YUV photo burst at ev[0], the app not told
        uint32_t gainTag = 0;  // xiaomi.hyos990.hdrGain (float, result of such a frame)
    };
    Hdr hdr;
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

// Opens a logical camera of two Samsung cameras (config "logical"): streams whose physical camera
// id is slavePhysicalId go to the slave, the rest to the master.
std::shared_ptr<::micam::IMicamDeviceSession> openDualSession(
        camera_module_t* module, const SessionOptions& master, const SessionOptions& slave,
        int slavePhysicalId, const std::shared_ptr<::micam::IMicamDeviceCallback>& callback, int* status);

}  // namespace hyos::micam
