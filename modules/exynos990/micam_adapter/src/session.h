// HyOS990: MIVI device session of the Exynos adapter over a Samsung camera3 device (plan step 4).
// By At30c, GPL-3.0-or-later.
#pragma once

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

// Opens camera `id` of the module and initializes it. nullptr with *status set on failure.
std::shared_ptr<::micam::IMicamDeviceSession> openSession(
        camera_module_t* module, int id, const std::shared_ptr<::micam::IMicamDeviceCallback>& callback,
        int* status);

}  // namespace hyos::micam
