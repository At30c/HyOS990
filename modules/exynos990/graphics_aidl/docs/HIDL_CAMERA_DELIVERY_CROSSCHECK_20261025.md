# Cross-check of the camera buffer delivery

Date: 25/10/2026  
Target: y2s/m2s, Exynos 990, bootloader `G985FXXSNHYB1`  
Study reference: S26+ (`out/fw/SM-S947B_EUX`)  
Android sources consulted: `hardware/interfaces`, `frameworks/native` and
`hardware/libhardware` on Google Git.

This document records only facts observed in binaries, disassembly,
device logs and official AOSP contracts. No S26+ blob was used
as a y2s driver.

## 1. The real y2s HIDL path

Audited files:

```text
out/fw/SM-G986B_AUT/vendor/lib64/libGrallocMapperCamera.so
out/fw/SM-G986B_AUT/vendor/lib64/libexynoscamera3.so
out/fw/SM-G986B_AUT/vendor/lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so
out/fw/SM-G986B_AUT/vendor/lib64/hw/gralloc.exynos990.so
```

### 1.1 `lock(void**)`

In the ARM64 symbol
`android::GrallocMapperCamera::Mapper::lock(..., void**)`, address `0x7a84`:

```text
0x7aa0  mov x0, xzr
0x7aac  bl mali_gralloc_lock_async(...)
```

The rest of the arguments are built like this:

```text
x1 = native_handle of the buffer
x2 = legacy usage received by the Mapper
x3..x6 = left, top, width, height of the Rect
x7 = output pointer
[sp] = acquire fence
```

So the `private_module_t` passed to `mali_gralloc_lock_async()` is
explicitly `nullptr`. The error return is converted to the HIDL error.

### 1.2 `lock(YCbCrLayout)`

In the equivalent ARM64 symbol, address `0x7aec`, the binary repeats the same
contract:

```text
0x7b18  mov x2, stack_layout
0x7b1c  mov x0, xzr
0x7b38  bl mali_gralloc_get_num_flex_planes(nullptr, handle, &count)
...
0x7bac  mov x0, xzr
0x7bbc  bl mali_gralloc_lock_flex_async(nullptr, handle, usage,
                                         left, top, width, height,
                                         &layout, acquire_fence)
```

After the lock, the mapper validates the flexible description and copies it into the
HIDL `YCbCrLayout`:

```text
y  = plane[0].top_left
cb = plane[1].top_left
cr = plane[2].top_left
yStride    = plane[0].v_increment
cStride    = plane[1].v_increment
chromaStep = plane[1].h_increment
```

When the description is invalid, it calls
`mali_gralloc_unlock(nullptr, handle)` and returns an error. The call to
`mali_gralloc_unlock` also uses `x0 = nullptr` in the disassembly.

### 1.3 Who calls this Mapper

`libexynoscamera3.so` has undefined symbols exactly for the two HIDL
overloads of `android::GrallocMapperCamera::Mapper::lock` and declares as
dependencies:

```text
android.hardware.graphics.allocator@2.0.so
android.hardware.graphics.mapper@2.0.so
libGrallocMapperCamera.so
libhidlbase.so
```

`android.hardware.graphics.mapper@2.0-impl-2.1.so` is a HIDL passthrough that
exports `HIDL_FETCH_IMapper`. It is a framework route; the camera also
has the private route above, linked directly to `libGrallocMapperCamera.so`.

## 2. The official HIDL/AOSP contract

The AOSP `IMapper@2.0` contract defines that `lock()` and `lockYCbCr()` receive:

```text
imported buffer
CPU usage
accessRegion
acquireFence
```

The mapper must wait for the acquire fence before exposing the memory and, on
`unlock()`, return a release fence when there is pending work.
`lockYCbCr()` must return the pointers and strides of the Y, Cb and Cr planes.

In the framework, `GraphicBufferMapper::lockAsync()` converts the Gralloc1
producer/consumer usages to the legacy usage and forwards the acquire fence;
`lockAsyncYCbCr()` does the same for the YCbCr layout. The camera does not receive a
`byte[]` through Binder: it receives a buffer `native_handle` and synchronization through
fences.

In Camera3, each `camera3_stream_buffer_t` contains the native handle, status,
acquire fence and release fence. The HAL must wait for the acquire fence before
writing, return `acquire_fence = -1` and provide the release fence when returning
the buffer to the framework.

## 3. Path observed on the S26+

Audited files:

```text
out/fw/SM-S947B_EUX/vendor/lib64/libsamsungcamerahwl_impl.so
out/fw/SM-S947B_EUX/vendor/lib64/hw/mapper.stableC-impl-sgr.so
out/fw/SM-S947B_EUX/vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr
```

In the ARM64 symbol
`android::hardware::camera::common::helper::HandleImporter::importBufferInternal`
(`libsamsungcamerahwl_impl.so`, region `0x38e50`), the S26+ does:

```text
GraphicBufferMapper::GraphicBufferMapper()
GraphicBufferMapper::importBufferNoValidate(rawHandle, &importedHandle)
```

In the symbol `HandleImporter::lockYCbCr` (`0x38f10`), it does:

```text
GraphicBufferMapper::preloadHal()
GraphicBufferMapper::lockYCbCr(importedHandle, usage, Rect, &android_ycbcr)
```

The `android_ycbcr` is zeroed before the call and the result is returned to the
camera pipeline. The camera binary does not directly call
`AIMapper_loadIMapper`, `mali_gralloc_lock_flex_async` or
`libGrallocMapperCamera.so`.

On that device, `libui`'s `GraphicBufferMapper` resolves the Stable-C graphics
mapper published by the AIDL allocator. `mapper.stableC-impl-sgr.so` exports
`AIMapper_loadIMapper`, `CameraFormatManager` and SGR metadata/plane layout
getters. The SGR contract reports the requested format, the FourCC format,
modifier, number of planes, offsets, strides and subsampling.

## 4. Proven difference

| Step | y2s/Exynos 990 | S26+ |
|---|---|---|
| Camera provider | HIDL Camera3/Samsung | AIDL Camera Provider v3 |
| Import used by the camera | private `Mapper::lock` + Gralloc1/Mali | `GraphicBufferMapper::importBufferNoValidate` |
| YUV lock | `mali_gralloc_lock_flex_async(nullptr, ...)` | `GraphicBufferMapper::lockYCbCr(...)` → Stable-C |
| Handle | Exynos 990 `private_handle_t`, private format `0x11d` observed in the preview | SGR handle with SGR metadata |
| Plane metadata | Mali's `android_flex_layout_t` structure | Stable-C `PlaneLayout`/metadata |
| Synchronization | acquire/release fence passed to the Mali helper | acquire/release fence of `GraphicBufferMapper`/Stable-C |

The decisive fact is that the S26+ does not "translate" an Exynos 990 handle: it uses its own
allocator and SGR layout. The similarity of the `lockYCbCr` name does not make
the formats interchangeable.

## 5. Consequence for the green/black bug

The disassembly invalidates the hypothesis that the original y2s required a
non-null `hw_module_t`. The bridge code must keep `nullptr` for the
Mali helpers until a trace from the device itself proves otherwise.

In the current Composer3 logs, the preview handle is `1440x1080`, private format
`0x11d`. `LOCK_FLEX` returns pointers, but the observed sampling
was `Y/Cb/Cr = 0/0/0`; converting that to RGBA inevitably produces uniform
green. Delivering the `0x11d` handle directly to HWC2 is also invalid if
HWC2 does not interpret that private layout, possibly resulting in green or black.

So the next correct test is not swapping the HIDL context by trial. It is
capturing the acquire fence and the real content after the lock in the same process,
comparing `android_flex_layout_t` with the offsets confirmed in
`gralloc.exynos990.so`, and only then deciding between a YUV→RGBA conversion or an
HWC2 route that knows `0x11d`.

## 6. Official sources consulted

- AOSP HIDL Mapper 2.0: `graphics/mapper/2.0/IMapper.hal` — contract of
  `lock`, `lockYCbCr`, acquire fence and release fence.
- AOSP HIDL Allocator 2.0: `graphics/allocator/2.0/IAllocator.hal` — return of
  stride and raw handles.
- AOSP Stable-C Mapper: `graphics/mapper/stable-c/include/.../IMapper.h` —
  `AIMapper_loadIMapper`, import/free/lock and metadata.
- AOSP `frameworks/native/libs/ui/GraphicBufferMapper.cpp` — import,
  usage conversion, YCbCr lock and fences.
- AOSP `hardware/libhardware/include/hardware/camera3.h` — ownership of the
  `native_handle` and the Camera3 acquire/release fence rules.
- AOSP Composer3 `LayerCommand.aidl` and `DisplayCommand.aidl` — buffer handle,
  composition and acquire fence sent by SurfaceFlinger.

URLs:

```text
https://android.googlesource.com/platform/hardware/interfaces/+/master/graphics/mapper/2.0/IMapper.hal
https://android.googlesource.com/platform/hardware/interfaces/+/79d13ff0f5cd3c4242445baf5b2f01a52f0ed06f/graphics/allocator/2.0/IAllocator.hal
https://android.googlesource.com/platform/hardware/interfaces/+/refs/heads/main/graphics/mapper/stable-c/include/android/hardware/graphics/mapper/IMapper.h
https://android.googlesource.com/platform/frameworks/native/+/master/libs/ui/GraphicBufferMapper.cpp
https://android.googlesource.com/platform/hardware/libhardware/+/main/include_all/hardware/camera3.h
https://android.googlesource.com/platform/hardware/interfaces/+/d6262f55d828a9f34ff3f5750efc74888e00a346/graphics/composer/aidl/android/hardware/graphics/composer3/LayerCommand.aidl
```

## 7. Live measurement: Photo on y2s with the global AIDL bridge (2026-10-29)

The measurement was made on a booted y2s, with the front camera open in
Photo mode, BeautyPhotoMaker active and the user's configuration preserved
(front_photo_beauty_type=2, smoothing level 2).

### 7.1 Stock path confirmed at runtime

cameraserver keeps
/vendor/lib64/libGrallocMapperCamera.so loaded. So, inside the HAL, the route
is still:

    libexynoscamera3.so
      -> GrallocMapperCamera::Mapper::lock(YCbCrLayout)
      -> mali_gralloc_get_num_flex_planes(nullptr, private_handle_t, ...)
      -> mali_gralloc_lock_flex_async(nullptr, private_handle_t, usage, ..., acquireFence)
      -> Y/Cb/Cr planes for the camera
      -> mali_gralloc_unlock(nullptr, private_handle_t)

The AIDL bridge does not replace that mapper and must not do so. It only receives the
preview buffer after Camera3 has produced it for the SurfaceView.

### 7.2 The bottleneck observed

The Photo session opened by BeautyPhotoMaker configured eight streams in the HAL:

| Output | Format | Size | Maximum buffers |
|---|---|---:|---:|
| preview | private/IMPL_DEF (0x11d) | 1440×1080 | 9 |
| preview callback | YUV_420_888 | 1440×1080 | 9 |
| capture 1 | JPEG + YUV + RAW16 | 3648×2736 | 7/5/5 |
| capture 2 | JPEG + YUV | 2944×2208 | 7/5 |
| thumbnail | YUV_420_888 | 512×384 | 7 |

The HAL logs recorded sehProcessCaptureRequest_5_0 between 100 and 246 ms and
the camera's own telemetry alternated between 10 and 20 fps in Photo. Video
mode does not create the same photo session and so does not show the same
slowness.

SurfaceFlinger still identifies the SurfaceView as format 0x11d and
DEVICE composition; the bridge uses a compatibility RGBA allocation only
for HWC2, because delivering the raw private_handle_t through Composer3 was already
validated as green/black. That copy must keep being optimized, but it does not
explain, alone, the 100+ ms pauses that already happen in the Camera HAL.

### 7.3 Correct direction of the fix

Do not disable Beauty, Night or Photo. The fix must make the Android 17 camera
build, on y2s, a stream configuration the Exynos 990 HAL can
sustain: keep the preview, the YUV callback needed for beauty and the capture
buffers used when the shutter is pressed, without announcing to the app a
RAW/multiple-capture topology incompatible with the continuous session.

Before changing that policy, compare each stream capability exposed by the
HAL with the equivalent configuration of the G986B stock camera. The validation must
cover preview, photo, front/rear switching, video and the modes that use YUV or
RAW.

## 8. Adapting the AIDL mapper to the stock camera contract (29/10/2026)

`mapper.exynos990_compat.so` started using, exclusively for the private format
`0x11d`, the same contract observed in the original y2s
`/vendor/lib64/libGrallocMapperCamera.so`:

- `mali_gralloc_get_num_flex_planes(nullptr, handle, &count)`;
- `mali_gralloc_lock_flex_async(nullptr, handle, legacy_usage, rect, layout, acquire_fence)`;
- `mali_gralloc_unlock(nullptr, handle)`.

Before this change, the AIDL route called the generic Gralloc1 callback, separating `producerUsage` and `consumerUsage` and passing `bridge().device`.
That does not match the proprietary Camera3 path: it uses
`private_module_t == nullptr` and receives a single legacy usage mask.

The adaptation preserves the Y/Cb/Cr DMA-BUF planes provided by Mali. The copy
to a linear area exists only because Stable-C's `IMapper::lock()` returns
a single pointer, while the proprietary format has separate planes. The stock
`libGrallocMapperCamera.so` stays in place and the Camera3 clients
stay linked to it; no proprietary blob was replaced.

The test image `vendor-graphics-camera-stock-contract-20261029-avb.img`
was rebuilt from the global vendor already installed, changing only
`/vendor/lib64/hw/mapper.exynos990_compat.so`. It preserves the
`u:object_r:same_process_hal_file:s0` contexts and has an AVB footer
`SHA256_RSA4096` with the project's test key.

## 9. Measuring the global preview bottleneck (29/10/2026)

With the camera open on the device, a five-second `simpleperf` sample of the
`android.hardware.graphics.composer3-service.exynos990` process recorded 9,017
samples and 4,271,063,701 cycles. **90.80%** of them were at offsets
`+0x32aac` to `+0x32ad0` of `libexynos990_composer3_contract.so`, which are the
NEON loop converting NV21 (`0x11d`) to RGBA. The process reached 100% of
one core during the measurement.

The vendor has the light path for that work: `hwcomposer.exynos990.so`
loads `libacryl.so`, which exposes the MPP/G2D/M2M compositors, including
CSC conversion and fences. The current Composer3 only reaches that path after
delivering an RGBA buffer to HWC2; that is why the conversion happens before, on the CPU.

The next work is adapting the passing of `private_handle_t` and fences to the
proprietary MPP/G2D, preserving the `0x11d` format, so the
YUV→RGB conversion is done by the hardware. Reducing or disabling Beauty/Night does not address
this cause and must not be used as a fix.

## 10. Containing the per-frame conversion cost (29/10/2026)

Since calling the `0x11d` handle directly reduced CPU usage, but left the
preview depending on an interpretation the current HWC2 has not confirmed, the
raw path stays off by default (`persist.vendor.exynos990.camera_mpp=0`).
The compatible path still uses the original `LOCK_FLEX` and the RGBA scratch buffer,
but now reuses the last converted buffer during the configured interval.

The default interval is 30 conversions per second. The property
`persist.vendor.exynos990.camera_convert_fps` accepts values from 5 to 60; the
limit is applied per layer and does not discard the buffer HWC2 is still
using. When the first frame does not exist yet, the conversion happens without
additional waiting. That reduces the work of the NV21→RGBA loop and prevents the
Composer from taking a whole core when the camera delivers more frames than the
interface needs.

The adjustment was built into the AIDL Composer3 and the installable module. The AVB image
`/tmp/vendor-graphics-camera-rate-limit-20261029-avb.img` was signed with
`SHA256_RSA4096`, has SHA-256
`6fded7d70273059e30da659d69204db8f75a0741442d42c37f5319833c81e893` and was
written in recovery with `dd` to `/dev/block/bootdevice/by-name/vendor`.
The first 1 MiB written matched the image and the 2112-byte AVB footer
stayed at the end of the partition. After the boot, the installed Composer3 was
confirmed with SHA-256
`78c00483060afab982f09149588ce3640970170f1a8fe3050c520e133f8e01b5`.

The device started with `persist.vendor.exynos990.camera_mpp=0`; the camera opened
without a crash and the Composer3 process stayed at about 1% CPU during the
capture. The raw MPP mode should only be re-enabled after fixing the description
of the private handle in HWC2.
