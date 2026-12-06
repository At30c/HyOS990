// HyOS990: video encoder format of the app's recording stream (record_format.cpp). By At30c,
// GPL-3.0-or-later.
#pragma once

#include <cstdint>

namespace hyos::micam {

// HAL_PIXEL_FORMAT_EXYNOS_YCbCr_420_SP_M: NV12 with the luma and the chroma in two buffers, the
// input the Exynos MFC encoders share (their input port is multi-plane).
constexpr int32_t kRecordFormat = 0x105;

// Wraps the configureStreams of the MIVI AIDL session so the recording stream gets kRecordFormat.
// Called once, when the provider is created (libmicamera_aidl_device.so is then loaded).
void installRecordFormatOverride();

}  // namespace hyos::micam
