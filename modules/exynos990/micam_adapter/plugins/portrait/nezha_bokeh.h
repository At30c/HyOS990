// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: the C API of nezha's libmiphone_capture_bokeh.so (Xiaomi dual-camera bokeh render, CPU
// only), as nezha's com.xiaomi.plugin.capbokeh (MiDualCamBokehPlugin) calls it. The library's
// strings are obfuscated and there is no public header: every offset below comes from the
// plugin's disassembly (PrepareToMiImage, PreLaunchBokeh, LaunchBokeh, ProcessBokeh,
// checkInputParamValid; docs/micam-portrait.md, "nezha bokeh API"). Field names follow the
// plugin's log messages; fields marked "unknown" are passed as the plugin passes them.
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::nezha {

// AlgoMultiCams::MiImage (the plugin keeps them 128 bytes apart).
struct MiImage {
    uint32_t format;        // 0: kMiFormat*
    uint32_t width;         // 4
    uint32_t height;        // 8
    uint32_t planeCount;    // 12
    uint32_t stride[3];     // 16
    uint32_t reserved28;    // 28
    uint32_t scanline[3];   // 32
    uint8_t reserved44[20]; // 44
    uint8_t* plane[3];      // 64
    uint8_t reserved88[8];  // 88
    int32_t fd[3];          // 96
    uint8_t reserved108[20];
};
static_assert(sizeof(MiImage) == 128);

constexpr uint32_t kMiFormatGray = 1000;     // Y8 and Y16 (the depth)
constexpr uint32_t kMiFormatYuv420 = 2000;   // HAL YCbCr_420_888 (35), NV12 planes
constexpr uint32_t kMiFormatNv21 = 2001;     // HAL NV21 (17)
constexpr uint32_t kMiFormatRaw16 = 4000;    // HAL RAW16 (32)

// MialgoCaptureBokehPreLaunch's argument (56 bytes, zero but for the two paths).
struct BokehPreLaunch {
    uint64_t reserved0;
    const char* paramsJson;  // 8: "/odm/etc/camera/dualcam_prebokeh_params_pro.json"
    const char* paramsDir;   // 16: "odm/etc/camera" (no leading slash, as nezha passes it)
    uint8_t reserved24[32];
};
static_assert(sizeof(BokehPreLaunch) == 56);

// MialgoCaptureBokehLaunch's argument (40 bytes): AlgoBokehInitParams.
struct BokehLaunch {
    const char* paramsJson;  // 0: "/odm/etc/camera/dualcam_bokeh_params_pro.json"
    int32_t mainWidth;       // 8
    int32_t mainHeight;      // 12
    int32_t reserved16[2];   // 16: zero
    int32_t auxWidth;        // 24: the second image of nezha's LaunchBokeh (its gain map input;
    int32_t auxHeight;       // 28  zero without one)
    int32_t auxStride;       // 32
    int32_t mdMode;          // 36: com.xiaomi.sessionparams.bokehMDmode; 1 is refused (nezha sends 0)
};
static_assert(sizeof(BokehLaunch) == 40);

// MialgoCaptureBokehProcess's first argument (48 bytes): the effect parameters.
struct BokehEffect {
    int32_t blurLevel;        // 0: from the aperture (nezha's default 11)
    int32_t focusX;           // 4: tap point, main image pixels (checked inside the image)
    int32_t focusY;           // 8
    int32_t reserved12[6];    // 12: zero
    int32_t outBokehLength;   // 36: written by the library (bytes it appended to the depth packet)
    int32_t reserved40;       // 40: zero
    int32_t unknown44;        // 44: nezha sets 4
};
static_assert(sizeof(BokehEffect) == 48);

// MialgoCaptureBokehProcess's second argument (72 bytes): the images.
struct BokehImages {
    MiImage* mainIn;          // 0: required
    MiImage* depth;           // 8: required, the depth packet (Y16 image, header below)
    int32_t depthLength;      // 16: required, the packet's valid length (its header's +148)
    int32_t reserved20;
    MiImage* mainOut;         // 24
    int32_t* outBokehLength;  // 32: points at BokehEffect::outBokehLength (< 0: input error)
    MiImage* gainmapIn;       // 40: optional
    MiImage* gainmapOut;      // 48: optional
    MiImage* evxIn;           // 56: optional
    float evxLuminance;       // 64: 1.0 without EVX
    uint8_t evxCrop;          // 68
    uint8_t reserved69[3];
};
static_assert(sizeof(BokehImages) == 72);

// The depth packet written by the capture depth library: nezha's plugin reads the valid length at
// +148, and after a successful render stores the tap point at +8/+12 and adds the bokeh data
// length the library appended to +148.
constexpr int kDepthHeaderFocusX = 8;
constexpr int kDepthHeaderFocusY = 12;
constexpr int kDepthHeaderLength = 148;
// The header's size: nezha passes the depth image with plane[0] moved this far, onto the library's
// own tagged data (MCBOKEHSOT first).
constexpr int kDepthHeaderSize = 152;

// Entry points (int: 0 = success). Every one takes the handle's address (nezha passes plugin+16).
using BokehPreLaunchFn = int (*)(void** handle, const BokehPreLaunch* params);
using BokehLaunchFn = int (*)(void** handle, const BokehLaunch* params);
using BokehProcessFn = int (*)(void** handle, BokehEffect* effect, BokehImages* images);
using BokehDestroyFn = int (*)(void** handle);

}  // namespace hyos::nezha
