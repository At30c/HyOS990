# Broken-down audit of the camera HIDL

Date: 29/10/2026  
Target: `y2s`/Exynos 990  
Main source: `out/target/y2s/work_dir`  
Compatibility reference: `out/fw/SM-G986B_AUT`  
Runtime logs: `/tmp/y2s-camera-shutter-key-20261029.log`,
`/tmp/y2s-camera-layout-20261029.log` and
`/tmp/y2s-camera-shutter-window-20261029.log`.

This document treats "the camera HIDL" as the complete set of the Camera3
HIDL path: Samsung provider, Android provider, device interfaces,
Camera3 session, buffer adapters, `camera.exynos990.so`,
`libexynoscamera3.so`, fences and the Mali/ION backend. The global AIDL
Composer3/allocator is documented only to separate the paths; it is not considered
part of the HIDL camera provider.

## 1. Confirmed topology

The observed path is:

```text
CameraService/framework
  -> sec-camera-provider-4-0
  -> vendor.samsung.hardware.camera.provider@4.0-service_64
  -> vendor.samsung.hardware.camera.provider@4.0.so
  -> vendor.samsung.hardware.camera.provider@4.0-legacy.so
  -> camera.device@1.0/3.2/3.3/3.4/3.5-impl.so
  -> vendor.samsung.hardware.camera.device@5.0-impl.so
  -> camera.exynos990.so
  -> libexynoscamera3.so
  -> libGrallocMapperCamera.so
  -> gralloc.exynos990.so + libion_exynos.so + libsync.so
  -> V4L2/FIMC-IS and kernel DMA-BUF buffers
```

The provider and the session are HIDL. The app does not talk directly to
`camera.exynos990.so`; it receives the answers through CameraService, which
converts the Camera3 structures into HIDL parcels.

## 2. Services and VINTF

### 2.1 Android provider

`vendor/etc/vintf/manifest.xml` declares:

```xml
<hal format="hidl">
    <name>android.hardware.camera.provider</name>
    <transport>hwbinder</transport>
    <version>2.6</version>
    <interface>
        <name>ICameraProvider</name>
        <instance>legacy/0</instance>
    </interface>
    <fqname>@2.6::ICameraProvider/legacy/0</fqname>
</hal>
```

The `rc` also publishes the earlier versions the framework may query:

```text
android.hardware.camera.provider@2.4::ICameraProvider legacy/0
android.hardware.camera.provider@2.5::ICameraProvider legacy/0
android.hardware.camera.provider@2.6::ICameraProvider legacy/0
```

### 2.2 Samsung extension

`vendor/etc/vintf/manifest/deviceManifest.xml` declares:

```xml
<hal format="hidl">
    <name>vendor.samsung.hardware.camera.provider</name>
    <transport>hwbinder</transport>
    <version>4.0</version>
    <interface>
        <name>ISehCameraProvider</name>
        <instance>legacy/0</instance>
    </interface>
</hal>
```

The service is started by
`vendor/etc/init/vendor.samsung.hardware.camera.provider@4.0-service_64.rc`:

```text
service sec-camera-provider-4-0 /vendor/bin/hw/vendor.samsung.hardware.camera.provider@4.0-service_64
    interface vendor.samsung.hardware.camera.provider@4.0::ISehCameraProvider legacy/0
    interface android.hardware.camera.provider@2.6::ICameraProvider legacy/0
```

It runs as the `cameraserver` user, with the groups `camera`, `input`, `drmrpc`,
`media_rw`, `sdcard_rw` and `vendor_secdir`, the `SYS_NICE` capability and the
`HighPerformance CameraServiceCapacity` profiles.

### 2.3 State on the device

After the last boot, the active process was:

```text
7101 vendor.samsung.hardware.camera.provider@4.0-service_64
7284 cameraserver
```

`init.svc.sec-camera-provider-4-0=running` and
`init.svc.cameraserver=running`. There is no active AIDL camera provider on the
device.

## 3. The `ICameraProvider` contract

The binary `vendor.samsung.hardware.camera.provider@4.0.so` exports the
HIDL `BpHw`/`BnHw` implementations and the following groups of operations:

| Operation | Delivers | Evidence |
| --- | --- | --- |
| `getCameraIdList`/`sehGetCameraIdList` | available logical and physical IDs | `BpHwSehCameraProvider` symbols |
| `getCameraDeviceInterface_V1_x` | HIDL 1.x device for old clients | exported symbol |
| `getCameraDeviceInterface_V3_x` | HIDL 3.2 device for Camera3 | exported symbol |
| `getVendorTags` | sections, names and types of the Samsung tags | exported symbol |
| `setCallback` | provider status/plug-in callback | exported symbol |
| `notifyDeviceStateChange` | physical device state | exported symbol |
| `isSetTorchModeSupported` | flash/torch support | exported symbol |
| `getConcurrentStreamingCameraIds` | combinations of simultaneous cameras | exported symbol |
| `isConcurrentStreamCombinationSupported` | validation of a concurrent combination | exported symbol |
| HIDL base | `interfaceChain`, `getHashChain`, `linkToDeath`, `ping`, `debug` | HIDL vtables present |

The provider produces no pixels. It locates the HIDL device, opens a session and
forwards the configuration and the requests to the native Camera3 HAL.

## 4. The device and Camera3 session contract

The provider executable imports the HIDL interfaces
`android.hardware.camera.device@1.0`, `@3.2`, `@3.3`, `@3.4`, `@3.5` and
`@3.6`. The implementations present in the vendor are:

```text
vendor/lib64/camera.device@1.0-impl.so
vendor/lib64/camera.device@3.2-impl.so
vendor/lib64/camera.device@3.3-impl.so
vendor/lib64/camera.device@3.4-impl.so
vendor/lib64/camera.device@3.5-impl.so
vendor/lib64/vendor.samsung.hardware.camera.device@5.0-impl.so
```

`vendor.samsung.hardware.camera.device@5.0-impl.so` is a Samsung HIDL adapter
on top of the Camera3 sessions. The contract delivered to the HAL is equivalent to
these Camera3 operations:

| Phase | Delivered to the next stage |
| --- | --- |
| open device | `camera3_device_t` and its `camera3_device_ops_t` table |
| initialize | callbacks for `notify()` and `process_capture_result()` |
| query characteristics | static `camera_metadata` and vendor tags |
| configure streams | `camera3_stream_configuration_t`, usages, dataspace, rotation and `max_buffers` |
| send request | `camera3_capture_request_t`, settings, input buffer and output buffers |
| return result | `camera3_capture_result_t`, partial/final metadata, status and release fences |
| flush | ends pending requests and returns buffers/fences |
| close | releases the session, V4L2 nodes and buffer pools |

In `camera.exynos990.so` the high-level entry points were confirmed:

```text
HAL3_camera_device_configure_streams
HAL3_camera_device_process_capture_request
HAL_isStreamCombinationSupported
HAL_concStreamCombSupported
HAL_getConcurrentStreamingCameraIds
```

The same HAL shows `configureStreams`, `initializeDevice`,
`processCaptureRequest` and `construct_default_request_settings` of the
`ExynosCamera` class.

## 5. Streams actually delivered to the HAL

In the configuration captured on 29/10, the HIDL adapter delivered these streams to the
HAL:

| ID | Format | Size | Option | Type |
| ---: | --- | ---: | ---: | --- |
| 0 | `IMPLEMENTATION_DEFINED` (`0x22`) | 1440x1080 | `0x1` | OUTPUT preview |
| 1 | `YUV_420_888` (`0x23`) | 1440x1080 | `0x1` | OUTPUT preview |
| 2 | `YUV_420_888` (`0x23`) | 480x360 | `0x101` | auxiliary OUTPUT |
| 3 | `JPEG` (`0x21`) | 4032x3024 | `0x2` | photo OUTPUT |
| 4 | `YUV_420_888` (`0x23`) | 4032x3024 | `0x2` | post-processing OUTPUT |
| 5 | `RAW16` (`0x20`) | 4032x3024 | `0x2` | RAW OUTPUT |
| 6 | `RAW16` (`0x20`) | 4864x3648 | `0x340002` | high-resolution RAW OUTPUT |
| 7 | `YUV_420_888` (`0x23`) | 512x384 | `0x4` | thumbnail |

The internal UniHal log also records `RAW_CAPTURE` streams at the sizes
4032x3024 and 4864x3648. After usage normalization, those streams appear
with `grallocUsage=0x20003` and `maxBuffers=5`.

The 1440x1080 preview uses the Exynos private format `0x11d` in the Mali
backend. That value is not the same as the public `YUV_420_888` format; it is a
private handle whose layout can only be obtained through `LOCK_FLEX`/`lock_ycbcr`.

## 6. The HIDL buffer contract

Each `camera3_stream_buffer_t`/equivalent HIDL structure delivers:

```text
native_handle_t* buffer
status           (OK or a HAL error)
acquire_fence    (fd the producer must wait for)
release_fence    (fd the consumer must wait for)
```

Rules confirmed by the Camera3 contract and by the HAL symbols:

1. The HAL must not write before consuming the `acquire_fence`.
2. The request return must mark the acquire fence as consumed (`-1` or
   the equivalent in the HIDL parcel).
3. If the HAL is still using the DMA-BUF, it returns a release fence.
4. The `native_handle_t` still belongs to the framework; the HAL only retains
   the reference during the request and does not close FDs it does not own.
5. `flush` must return every pending buffer, including on error.

`libexynoscamera3.so` imports `libsync.so` and exports the
`ExynosCameraFence` class, with `getAcquireFence`, `getReleaseFence`, `wait`,
`isValid` and `waitFence`. That confirms fences are not just ignored
metadata: they are part of the HAL's physical flow.

## 7. The private mapper/allocator contract used by the camera

`libexynoscamera3.so` declares directly:

```text
android.hardware.graphics.allocator@2.0.so
android.hardware.graphics.mapper@2.0.so
libGrallocMapperCamera.so
```

`libGrallocMapperCamera.so` depends on:

```text
libhardware.so
liblog.so
libcutils.so
libGLESv1_CM.so
libion_exynos.so
libsync.so
libutils.so
android.hardware.graphics.mapper@2.0.so
libnativewindow.so
```

The exported symbols the HAL uses include:

```text
mali_gralloc_lock_async
mali_gralloc_lock_ycbcr
mali_gralloc_lock_ycbcr_async
mali_gralloc_lock_flex_async
mali_gralloc_get_num_flex_planes
mali_gralloc_unlock_async
mali_gralloc_unlock
mali_gralloc_ion_map / mali_gralloc_ion_unmap
mali_gralloc_ion_sync_start / mali_gralloc_ion_sync_end
android::GrallocMapperCamera::Mapper::lock(..., void**)
android::GrallocMapperCamera::Mapper::lock(..., YCbCrLayout*)
android::GrallocMapperCamera::Mapper::unlock(...)
```

The disassembly of the original implementation confirmed that the private Mali
helpers receive `private_module_t* = nullptr`, the `native_handle_t`, usage, access
region and acquire fence. That `nullptr` is part of the observed ABI; inserting a
different `hw_module_t` changes the contract and is not a safe fix.

### 7.1 `lock(void**)`

It is used for buffers the HAL treats as linear memory. The mapper validates the
region, calls `mali_gralloc_lock_async` and returns the virtual pointer.
`unlock` calls the matching Mali helper and may return a fence.

### 7.2 `lock(YCbCrLayout*)`

For YUV, the mapper queries `mali_gralloc_get_num_flex_planes`, calls
`mali_gralloc_lock_flex_async` and converts `android_flex_layout_t` into the
HIDL `YCbCrLayout`:

```text
y          = plane[0].top_left
cb         = plane[1].top_left
cr         = plane[2].top_left
yStride    = plane[0].v_increment
cStride    = plane[1].v_increment
chromaStep = plane[1].h_increment
```

If the layout does not have the expected planes, the mapper unlocks the handle and
returns an error. AFBC and formats that cannot be represented as a flex layout cannot be
treated as linear YUV.

### 7.3 Private handle `0x11d`

The device trace showed that the `0x11d` preview has Y and UV in separate
DMA-BUFs. In the observed layout, Y and UV are not a single contiguous region.
Since the Y limit is not page-aligned, it is not correct to fabricate a
contiguous pointer just by `mmap`ing the two FDs. The current adapter uses a scratch buffer for
CPU locks and copies back on `unlock`; the original Mali handle stays
preserved for the HAL/HWC.

## 8. Internal deliveries of the Exynos HAL

`libexynoscamera3.so` uses:

```text
libexynosv4l2.so       -> V4L2/FIMC-IS nodes
libion_exynos.so       -> DMA-BUF allocation and mapping
libsync.so             -> acquire/release fences
libhwjpeg.so           -> JPEG
libcsc.so              -> color space conversion
libexynosutils.so      -> Exynos utilities
libexynoscamera_plugin*.so -> proprietary post-processing
```

The physical flow is, therefore:

```text
camera3_capture_request
  -> ExynosCamera::processCaptureRequest
  -> ExynosCameraNode/Pipe/MCPipe
  -> V4L2/FIMC-IS
  -> DMA-BUF/ION
  -> ExynosCameraFence
  -> camera3_capture_result
```

The HAL symbols confirm nodes and stages for sensor, ISP, JPEG, GDC,
remosaic, ZSL, RAW and post-processing. The FIMC-IS-specific kernel and the
proprietary ioctls cannot be fully rebuilt from these
stripped blobs; that part stays marked as **not decoded**.

## 9. Metadata and vendor tags

The provider publishes `getVendorTags` and the HAL uses `libcamera_metadata.so` for
settings and results. The logs showed calls for Samsung tags such as
`samsung.android.control.nightModeSuggestion` and
`samsung.android.control.nightIconState` that the current layer does not find.
Those messages are missing metadata tags, not a failure of the HIDL
transport nor proof that the buffer is corrupted.

## 10. Separation from the global graphics AIDL

The current state of the device is deliberately hybrid:

```text
Global AIDL Composer3       -> SurfaceFlinger/composition
Global AIDL allocator       -> the framework's GraphicBufferAllocator
Stable-C mapper bridge       -> selected graphics clients
Camera Provider HIDL 2.6/4.0 -> camera provider and sessions
Mali HIDL Gralloc/Mapper    -> private ABI of camera.exynos990.so
```

The fact that `libui` uses global AIDL does not remove the camera HAL's direct HIDL
dependencies. `vendor.samsung.hardware.camera.provider@4.0-service_64`
still loads the HIDL mapper 2.0/3.0/4.0 libraries, and
`libexynoscamera3.so` stays linked to `allocator@2.0`, `mapper@2.0` and
`libGrallocMapperCamera.so`.

## 11. What was confirmed and what is missing

### Confirmed

- Android HIDL provider 2.6 and Samsung extension 4.0;
- Camera3 HIDL session 3.2–3.6 and Samsung device adapter 5.0;
- Camera3 configure/request/flush entry points;
- eight real streams of preview, photo, auxiliary video, thumbnail and RAW;
- private format `0x11d` and the separate Y/UV layout;
- the `LOCK_FLEX`, `YCbCrLayout`, acquire/release fence contract and `nullptr` in
  `private_module_t`;
- ELF dependencies and the V4L2/ION/sync chain;
- HIDL provider active on the device.

### Not yet confirmed by instrumentation

- the complete table of FIMC-IS ioctls and their arguments in the kernel;
- every AFBC modifier and non-linear internal format;
- each physical FD of `private_handle_t` in every RAW/ZSL mode;
- the exact timestamp of each acquire/release fence in every request;
- the protected buffer contract without running a controlled DRM test.

## 12. Consequence for a future migration

It is not possible to replace the camera HIDL by only deleting the
`camera.device@*` libraries or swapping `libGrallocMapperCamera.so`. The migration would require
an AIDL Camera provider, an AIDL device/session adapter, importing the
Mali handles, `YCbCrLayout`/`PlaneLayout` equivalence, fence ownership,
vendor tags, RAW/ZSL streams and handling of protected buffers.

Until those contracts are implemented and tested, the correct configuration is
to keep the HIDL provider and modernize only the graphics path that does not change the
private ABI of the Exynos 990 HAL.

## 13. Commands to reproduce the audit

```bash
readelf -d out/target/y2s/work_dir/vendor/bin/hw/vendor.samsung.hardware.camera.provider@4.0-service_64
readelf -d out/target/y2s/work_dir/vendor/lib64/libexynoscamera3.so
nm -D --defined-only out/target/y2s/work_dir/vendor/lib64/libGrallocMapperCamera.so
adb shell su -c 'ps -A -o PID,NAME,ARGS | grep -Ei "camera|cameraserver"'
adb shell su -c 'getprop | grep -Ei "init.svc.*camera|camera\.unihal"'
```
