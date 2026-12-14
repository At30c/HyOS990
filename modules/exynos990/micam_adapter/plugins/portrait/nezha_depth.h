// SPDX-License-Identifier: GPL-3.0-or-later
// HyOS990: the C API of nezha's libmiphone_capture_depth.so (Xiaomi dual-camera capture depth, CPU
// only, no library loaded at run time), as nezha's com.xiaomi.plugin.capdepth
// (MiDualCamDepthEXPlugin) calls it. Every entry point takes the handle's address and, but for the
// destroy calls, a JSON object: the library's aisp_json, a renamed nlohmann::basic_json 3.11.0-3.11.2
// with the default template arguments (16-byte nodes, std::map objects), so nlohmann::json has its
// layout. No public header: the keys, value types and the depth packet header below come from the
// plugin's disassembly (preLaunchDepth, InitDepth, ProcessDepth, PrepareToAIspDepthImage and the
// to_json helpers it inlines; docs/micam-portrait.md, "nezha depth API").
// By At30c, GPL-3.0-or-later.
#pragma once

#include <cstdint>

#include <nlohmann/json.hpp>

namespace hyos::nezha {

using AispJson = nlohmann::json;
static_assert(sizeof(AispJson) == 16, "aisp_json nodes are 16 bytes");

constexpr int64_t kAispJsonVersion = 65536;

// AIspImage format codes (PrepareToAIspDepthImage): HAL YCbCr_420_888 (NV12 planes) is 205 with
// elem_type 1, Y16 is 6 with elem_type 3, Y8 is 0 with elem_type 1; pattern -1 for all. Other HAL
// formats (NV21 included) are refused by the plugin.
constexpr int kAispFormatYuv420 = 205;
constexpr int kAispFormatY16 = 6;
constexpr int kAispFormatY8 = 0;
constexpr int kAispElem8 = 1;
constexpr int kAispElem16 = 3;

// AispAlgoProcessor::getCameraTypeWithSensorType (libaispalgoprocessor): Xiaomi camera role 0
// (wide) is 1, 21 (ultra wide) 2, 20 (tele) 3, 23 (ultra tele) 4. The plugin's defaults (no sensor
// info) are main 1, aux 2. Sensor mode: getAIspSensorModeForBokeh maps the normal mode (0) to 0.
constexpr int kSensorWide = 1;
constexpr int kSensorUltraWide = 2;

// frame_info: the main image aspect (InitDepth): 1 for 4:3 (and 3:2), 2 for 16:9, 3 or 4 else.
constexpr int kFrameInfo4x3 = 1;

// Calibration slots of the launch object (calib_buffer, calib_buffer_2, calib_buffer_3).
constexpr int kCalibSlotBytes = 10000;

// The depth packet the library fills behind a header the plugin writes (ProcessDepth): the output
// image's first plane starts kDepthHeaderBytes into the engine's Y16 buffer, out_valid_size goes in
// with that value and comes back as the valid length. Header fields (int32): 0: 128, 4: 152 (its
// size), 8/12: focus point, 16: blur level, 20/24: output image size, 28: 4, 32: 131, 148: the valid
// length (0 when the library failed; our capbokeh reads it there, see nezha_bokeh.h).
constexpr int kDepthHeaderBytes = 152;
constexpr int kDepthHeaderTag = 128;
constexpr int kDepthHeaderField28 = 4;
constexpr int kDepthHeaderField32 = 131;

// Entry points (int: 0 = success).
using DepthCallFn = int (*)(void** handle, AispJson* params);
using DepthProcessFn = int (*)(void** handle, AispJson* in, AispJson* out);
using DepthDestroyFn = int (*)(void** handle);

}  // namespace hyos::nezha
