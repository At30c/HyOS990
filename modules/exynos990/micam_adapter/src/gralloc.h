// HyOS990: gralloc buffer import for the Exynos MIVI adapter. The framework hands raw buffer
// handles (fds duplicated from the AIDL NativeHandle by libmicamera_aidl_device, not imported),
// while the Samsung camera HAL needs handles imported through the gralloc mapper, as the AOSP
// camera providers do (HandleImporter): on the vendor gralloc module when there is one (gralloc1),
// otherwise through the process's libui GraphicBufferMapper, the singleton the MIVI core uses
// (HIDL mapper 4.0 on the LineageOS vendor of 19/12/2026). By At30c, GPL-3.0-or-later.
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
// width, 06/12/2026: fd0 18292736 bytes for 4032x3024). Since 22/12/2026 the swap runs on the
// MSCL hardware scaler, in place (a 1:1 NV21 to NV12 pass, src/hwscaler.h), and on the CPU only
// when the scaler refuses or fails, or with /data/vendor/camera/hyos_mscl_software; *hardware (if
// given) tells which. Returns false when the buffer does not have that layout.
bool swapChroma(buffer_handle_t handle, uint32_t width, uint32_t height, bool* hardware = nullptr);

// Copies a semi-planar 4:2:0 frame (the same fd 0 layout as swapChroma) between two buffers of
// the same size. Returns false when either buffer is smaller than the frame or cannot be mapped.
bool copyFrame(buffer_handle_t from, buffer_handle_t to, uint32_t width, uint32_t height);

// Rewrites a packed RAW16 frame (fd 0, stride == width) in place as min(v × mul + add, max).
// Returns false when the buffer is smaller than the frame or cannot be mapped.
bool scaleRaw16(buffer_handle_t handle, uint32_t width, uint32_t height, int mul, int add, int max);

// The semi-planar 4:2:0 layout of an imported buffer, from the mapper's PLANE_LAYOUTS (with the
// Stable-C mapper only): row pitch of the luma and chroma planes, their offsets as the mapper gives
// them, and the chroma order. False for another layout or without the Stable-C mapper.
struct YuvPlanes {
    uint32_t lumaStride = 0, chromaStride = 0;
    int64_t lumaOffset = 0, chromaOffset = 0;
    bool vuOrder = false;  // Cr before Cb (NV21)
};
bool yuvPlanesOf(buffer_handle_t handle, YuvPlanes* out);

}  // namespace hyos::micam
