# Audit of the camera AIDL route on the S26+ and the y2s

## Result

The S26+ uses two different AIDL contracts that take part in the camera:

1. `android.hardware.camera.provider` AIDL v3 to publish the provider and the
   camera sessions;
2. `android.hardware.graphics.allocator` AIDL v2 plus
   `mapper.stableC-impl-sgr.so` to allocate, import, lock and describe the
   camera buffers.

The y2s does not have the first contract in its vendor. It publishes the HIDL provider
`android.hardware.camera.provider@2.6` and
`vendor.samsung.hardware.camera.provider@4.0`. The internal HAL is still a
C Camera3 implementation (`camera.exynos990.so`) that calls the Mali Gralloc1 through
`libGrallocMapperCamera.so`.

Therefore, copying the S26+ AIDL provider or SGR mapper is not a valid
conversion. The S26+ AIDL provider is a layer over a different camera HAL, sensors,
formats and SGR handles.

## How the S26+ delivers the camera

The service in the dump is:

```
vendor/bin/hw/vendor.samsung.hardware.camera.provider-service_64
vendor/etc/init/vendor.samsung.hardware.camera.provider-service_64.rc
vendor/etc/vintf/manifest/vendor.samsung.hardware.camera.provider-service.xml
```

The manifest registers:

```
android.hardware.camera.provider/ICameraProvider/internal/0  (AIDL v3)
```

The executable imports the provider and device AIDL interfaces, including
`android.hardware.camera.provider-V3-ndk.so`,
`android.hardware.camera.device-V3-ndk.so`,
`vendor.samsung.hardware.camera.provider-V1-ndk.so` and
`vendor.samsung.hardware.camera.device-V1-ndk.so`. It publishes the service as
`cameraservice` and delivers AIDL sessions to the Android 17 framework.

The provider does not implement capture by itself. It loads the camera HAL
`camera.s5e9965.so` and the libraries `libsamsungcamerahal.so` and
`libsamsungcamerahalutils.so`. The HAL still exposes the Camera3 chain
internally (`camera3_stream_configuration`, `camera3_device` and
`camera3_capture_request`). AIDL is the external transport; the
sensor/ISP pipeline stays proprietary.

## How buffers reach the camera on the S26+

The S26+ AIDL allocator is started by:

```
vendor/bin/hw/android.hardware.graphics.allocator-aidl-service-sgr
vendor/etc/init/android.hardware.graphics.allocator-aidl-service-sgr.rc
```

The main manifest registers `IAllocator/default` at version 2. The service
returns the Stable-C mapper suffix, and the framework loads:

```
vendor/lib64/hw/mapper.stableC-impl-sgr.so
```

The mapper SELinux context is:

```
mapper/stableC-impl-sgr u:object_r:hal_graphics_mapper_service:s0
```

The SGR mapper contains a camera-specific implementation
(`CameraFormatManager`) and handles `CAMERA_INPUT`, `CAMERA_OUTPUT`, YUV formats,
plane layouts, alignment, metadata and SGR handles. This is what prevents
the AIDL provider from receiving a buffer with a geometry different from what the
HAL expects.

The AIDL provider also keeps dependencies on
`android.hardware.graphics.mapper@2.0.so`, `@3.0.so` and `@4.0.so`. This shows
that the S26+ camera migration did not remove all the old ABI at once;
some compatibility routes stay available even with an AIDL allocator and
provider.

## Differences on the y2s

The y2s publishes:

```
android.hardware.camera.provider@2.6::ICameraProvider/legacy/0
vendor.samsung.hardware.camera.provider@4.0::ISehCameraProvider/legacy/0
```

The provider depends on:

```
android.hardware.camera.provider@2.4.so
vendor.samsung.hardware.camera.provider@4.0.so
vendor.samsung.hardware.camera.provider@4.0-legacy.so
android.hidl.allocator@1.0.so
android.hidl.memory@1.0.so
```

The HAL `camera.exynos990.so` depends on
`android.hardware.graphics.allocator@2.0.so`, `libhardware.so` and
`libexynoscamera3.so`. The image path uses
`libGrallocMapperCamera.so`, which directly calls:

```
mali_gralloc_lock
mali_gralloc_lock_flex_async
mali_gralloc_lock_ycbcr
mali_gralloc_unlock
mali_gralloc_get_num_flex_planes
```

`libexynoscamera3.so` also computes Gralloc1 usages specific to camera,
ZSL, video and composition. These values cannot be replaced by the S26+ SGR
layout.

## Conclusion for the migration

The correct first step is to create an **adapter AIDL provider** for the y2s that:

1. publishes `android.hardware.camera.provider/ICameraProvider/internal/0`;
2. loads the existing `camera.exynos990.so` through the Camera3 contract;
3. converts the AIDL `ICameraDeviceSession` to
   `camera3_stream_configuration`, requests, results and fences;
4. keeps `libGrallocMapperCamera.so` for the Exynos 990 Mali handles;
5. uses the AIDL allocator/mapper only for the buffers that go through the
   framework, without copying `mapper.stableC-impl-sgr.so`.

The AIDL provider can initially coexist with the HIDL mapper used by the legacy
HAL. After validating preview, capture, video, ZSL, RAW and the front camera,
we can remove the HIDL provider. Removing the HIDL mapper before that validation
would break the `libGrallocMapperCamera.so` route, because it still calls the
Gralloc1/Mali ABI directly.

### Evidence from the audited binaries

```
S26+ provider AIDL:
6a6002f0a30bf1a462a3bcdd67e88a179e020ae2727279254e257700b33850b9

S26+ camera.s5e9965.so:
b0cd5e5377cebf397fbd9f2084bd8da0f7cc0fa9290eed3bb2d72cfde8c5a7f8

y2s provider HIDL:
c040309023f81b1d86781644d846f2488f4e0549d6462ee791b7945c682d210b

y2s camera.exynos990.so:
357d209d3b40c664d7097edb21c29ed7d2d4c38154b2efc119a1f2b6df0c0844
```

## Adjustment based on the original driver

The bridge does not use only the S26+ API names. The original y2s
`gralloc.exynos990.so` was disassembled to confirm the contract the camera already
uses. `mali_gralloc_lock_ycbcr()` reads the allocation format at
`private_handle_t + 0x50`, the
Y stride at `+0x5c`, the chroma offset/stride at `+0x68/+0x6c` and the second
YV12 planar offset at `+0x78`. The same code confirms the Cb/Cr order of NV12,
NV21 and YV12. These values now live in
`include/exynos990/graphics_contract.h` and are consumed by the allocator and the
mapper.

The usage conversion was also fixed: `CAMERA_OUTPUT` goes only to the
Gralloc1 producer, `CAMERA_INPUT` only to the consumer, and the legacy
`GPU_DATA_BUFFER` bit is not confused with `SENSOR_DIRECT_DATA`. The isolated test
allocates YUV with `CAMERA_OUTPUT` and validates the usage metadata in the round-trip.

For flexible formats other than NV12, NV21 and YV12, the mapper
queries `mali_gralloc_lock_flex_async()` on the handle itself and serializes the
real planes; if the driver does not offer a valid description, it safely returns
`UNSUPPORTED`.

This is a step in retiring the HIDL interfaces, not a blind
replacement of the Mali backend. The HAL `camera.exynos990.so` keeps using
`libGrallocMapperCamera.so` while the source implementation does not yet cover
AFBC, all internal formats and the original driver's fences.

## Adjustment for the private format 0x11d (2026-10-22)

The audit of the original `gralloc.exynos990.so` confirmed that the camera
output buffer in format `0x11d` has Y and UV in separate DMA-BUFs. The
original `libGrallocMapperCamera.so` remains the source for obtaining the
pointers through `LOCK_FLEX`; no S26+ layout was applied to the handle.

`mapper.exynos990_compat.so` now provides a contiguous YUV scratch only
during the CPU lock of that format. On unlock, it copies the rows to the
original planes and frees the mapping. Nested locks are kept on a per-handle
stack to follow the two calls that the Android 17 `GraphicBufferMapper`
makes during post-processing. The test image was installed
with AVB through TWRP on the `G985FXXSNHYB1`/`m2s` device: when opening the preview, the
mapper no longer produced `SIGSEGV`, `SIGBUS`, `BAD_BUFFER` or
`Function not implemented`.

In the manual capture of 10/22, the still route also completed: the log recorded
`20261022_210331.jpg` (2,700,030 bytes) and `20261022_210341.jpg` (3,037,072
bytes), both written to `DCIM/Camera` and indexed by MediaProvider. A later
failure happened only when closing another session, when
`eden_runtime` received `SIGSEGV` and the camera dropped pending frames. That is
separate from the lock bridge and does not invalidate the saved photos. The 10 ms
timeouts of `AutoBeautyPhotoMaker` remain a sign of post-processing latency;
the binary with nested lock reuse was built, but still has to be
validated on its own on the device.
