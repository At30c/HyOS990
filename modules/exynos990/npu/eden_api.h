/*
 * HyOS990: declarations of the Samsung Exynos EDEN neural network runtime C API (EDEN 1.6.2x, the
 * NPU/GPU/CPU runtime of the Exynos 990 vendor). By At30c, GPL-3.0-or-later.
 *
 * Samsung publishes no header for this API. These declarations were written from the vendor
 * binaries of the LineageOS 24.0 y2s build (no Samsung code is copied):
 *   - function names and argument types: the C++ symbols of libeden_nn.so and
 *     libeden_nn_on_vendor.so (eden::nn::EdenNN::*), which keep their full signatures;
 *   - structure layouts and enum values: how Samsung's own client, libVPL (libvpl.so, the camera
 *     face detector that loads /vendor/firmware/NPU_NFD_P4.7.tflite), fills them
 *     (VPL_NnEngineEden::Init/Run, VPL_NnEngineFactory, VPL_EdenRequestsHandler).
 * Fields whose meaning is not known are named by offset and filled the way libVPL fills them.
 *
 * Two libraries export the same C API:
 *   libeden_nn.so            runtime in the calling process (libeden_rt, /dev/vertex10);
 *   libeden_nn_on_vendor.so  forwards to the eden_runtime HIDL service
 *                            (vendor.samsung_slsi.hardware.eden_runtime@1.0).
 * The probe loads either one with dlopen; nothing links against them.
 */
#ifndef HYOS_EDEN_API_H
#define HYOS_EDEN_API_H

#include <stdint.h>

typedef uint64_t eden_addr_t;  // addr_t in the symbols (unsigned long on arm64)

// __EdenPreference: 12 bytes, passed by value (two registers).
enum { EDEN_HW_ALL = 0, EDEN_HW_NPU = 1, EDEN_HW_GPU = 2, EDEN_HW_CPU = 3 };  // libVPL "ALL/NPU/GPU/CPU"
enum { EDEN_MODE_NORMAL = 0, EDEN_MODE_BOOST = 1 };                             // libVPL edenBoostMode
typedef struct {
    int32_t hw;
    int32_t mode;
    int32_t word8;  // third word; meaning unknown (0 in the probe unless asked)
} EdenPreference;

// InitializeTarget() mask, as libVPL maps its HW choice: NPU 4, GPU 2 (others: Initialize()).
enum { EDEN_TARGET_CPU = 1, EDEN_TARGET_GPU = 2, EDEN_TARGET_NPU = 4 };

// __EdenModelFile: 40 bytes. libVPL opens .tflite files with format 1 and a path.
enum { EDEN_MODEL_FORMAT_TFLITE = 1 };
typedef struct {
    int32_t modelFileFormat;
    const char* pathToModelFile;
    int32_t lengthOfPath;  // strlen(path) + 1
    const int8_t* modelBuffer;  // 0 in libVPL
    int32_t lengthOfBuffer;     // 0 in libVPL
} EdenModelFile;

// EdenModelOptions: libVPL zeroes 160 bytes and sets these words (meanings unknown).
typedef struct {
    EdenPreference modelPreference;  // +0
    int32_t word12;                  // +12: 0
    int32_t word16;                  // +16: 5
    int32_t word20;                  // +20: 25000
    int32_t word24;                  // +24: -1
    int32_t word28;                  // +28: 1
    uint8_t reserved[128];           // +32: 0
} EdenModelOptions;

// __EdenBuffer: 16 bytes, filled by Allocate{Input,Output}Buffers (one per model tensor).
typedef struct {
    void* addr;
    int32_t size;
    int32_t word12;
} EdenBuffer;

// Completion callback: notify(&callback->requestId, value) stores a value other than -1 there.
typedef struct {
    eden_addr_t requestId;  // libVPL sets -1 before each run and waits until it changes
    int32_t executionNum;   // libVPL sets 1
    void (*notify)(eden_addr_t* addr, eden_addr_t value);
    uint64_t word24;
} EdenCallback;

// __EdenRequest (the first 40 bytes of libVPL's 56-byte request wrapper).
typedef struct {
    uint32_t modelId;
    EdenBuffer* inputBuffers;
    EdenBuffer* outputBuffers;
    EdenCallback* callback;
    uint64_t word32;  // 0 in libVPL
} EdenRequest;

// C API (both libraries). 0 is success.
typedef int (*eden_initialize_fn)(void);
typedef int (*eden_initialize_target_fn)(uint32_t target);
typedef int (*eden_open_model_fn)(EdenModelFile* file, uint32_t* modelId, EdenPreference pref);
typedef int (*eden_open_eden_model_fn)(EdenModelFile* file, uint32_t* modelId, EdenModelOptions* options);
typedef int (*eden_allocate_buffers_fn)(uint32_t modelId, EdenBuffer** buffers, int32_t* numOfBuffers);
typedef int (*eden_get_buffer_shape_fn)(uint32_t modelId, int32_t index, int32_t* a, int32_t* b,
                                        int32_t* c, int32_t* d);
typedef int (*eden_execute_model_fn)(EdenRequest* request, eden_addr_t* requestId, EdenPreference pref);
typedef int (*eden_free_buffers_fn)(uint32_t modelId, EdenBuffer* buffers);
typedef int (*eden_close_model_fn)(uint32_t modelId);
typedef int (*eden_shutdown_fn)(void);
typedef int (*eden_get_version_fn)(uint32_t modelId, int32_t* version);

#endif
