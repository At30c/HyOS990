// HyOS990: gralloc buffer import for the Exynos MIVI adapter. The framework hands raw buffer
// handles (fds duplicated from the AIDL NativeHandle by libmicamera_aidl_device, not imported),
// while the Samsung camera HAL needs handles imported through the gralloc mapper, as the AOSP
// camera providers do (HandleImporter). We use the port vendor's libui GraphicBufferMapper, the
// same singleton the MIVI core uses. By At30c, GPL-3.0-or-later.
#pragma once

#include <cutils/native_handle.h>

#include <cstdint>

namespace hyos::micam {

// Imports a raw handle (the raw handle stays owned by the caller). Returns nullptr on failure.
buffer_handle_t importBuffer(const native_handle_t* raw);

// Frees a handle returned by importBuffer.
void freeBuffer(buffer_handle_t handle);

// True for a buffer the MIVI core hands without a handle (null, or its empty placeholder with
// HAL buffer management): the adapter has to ask the core for one (requestStreamBuffers).
bool isEmptyBuffer(const native_handle_t* raw);

// Swaps the chroma bytes of a semi-planar 4:2:0 buffer in place (NV21 <-> NV12). The Samsung HAL
// fills YCbCr_420_888 as NV21; the MIVI capture plugins (from the MediaTek rodin) take it as NV12.
// Exynos gralloc keeps the whole image in fd 0, chroma right after the luma plane (stride ==
// width, 06/12/2026: fd0 18292736 bytes for 4032x3024). Returns false when the buffer does not
// have that layout.
bool swapChroma(buffer_handle_t handle, uint32_t width, uint32_t height);

}  // namespace hyos::micam
