# Secure face camera provider (`libhyos_secure_camera.so`)

The Samsung face HAL (`vendor.samsung.hardware.biometrics.face@2.0-service`) opens its own camera through the
vendor camera NDK and looks for the Samsung secure front camera: on the Exynos 990 that is camera 5 of the
Samsung HAL3 module (front, `SECURE_IMAGE_DATA` only, `samsung.android.control.availableFaceLockFpsRange` 8-30).
On HyOS990 the camera provider is the Xiaomi MIVI one (`hyos_micam_service`), which only hands over the cameras
of `hyos_micam.conf` and runs every session through the MIVI pipeline, which cannot touch protected buffers.

This library is a second provider inside `hyos_micam_service`: after the MIVI provider is registered, the
service `dlopen`s it and calls `hyos_secure_camera_start()`, which registers
`android.hardware.camera.provider.ICameraProvider/internal/1` (AIDL V2, the version rodin's MIVI provider in the same process links: the V1 and V2 NDK
libraries export the same symbols) with one camera,
`device@1.1/internal/10` (the face HAL skips ids above 19, the MIVI provider uses 0-5), opened as HAL camera 5 from the Samsung module the process already loaded. The
module is not initialized again and gets no callbacks from here (`init`, `set_callbacks` and
`notify_device_state_change` belong to the MIVI side), and the process-wide vendor tag descriptor is kept.
cameraserver shows a camera whose only capability is `SECURE_IMAGE_DATA` to vendor clients only.

- `src/secure_provider.cpp`: the provider (from the LineageOS Samsung AIDL camera provider, Apache-2.0).
- The device and session classes are LineageOS `hardware/samsung` `aidl/camera/device`; the camera helpers are
  AOSP `hardware/interfaces` `camera/common/default` (via LineageOS); four patches:
  - `patches/0001-camera-module-preinitialized.patch`: `CameraModule::init()` skips `camera_module->init()`
    when the caller set `hyos_camera_module_preinitialized`;
  - `patches/0002-handle-importer-rodin-libui.patch`: no `gralloctypes/Gralloc4.h` (HIDL mapper headers; the
    AIDL types it brought are included directly) and no SMPTE 2094-50 calls, which rodin's Android 15 libui
    (the one `hyos_micam_service` loads first) does not have.
  - `patches/0003-session-instrumentation.patch` (CameraDeviceSession): in the secure face shot modes (22, 23)
    the CPU usage bits are removed from the output streams the HAL sees (it maps every stream with CPU usage,
    and its secure-camera usage makes the buffers ION_FLAG_PROTECTED, which cannot be mapped); the Samsung
    stream fields are zeroed and the stream fields, session parameters and first requests are logged;
  - `patches/0004-camera-module-samsung-session-keys.patch` (CameraModule): the Samsung session keys
    (`samsung.android.request.availableSessionKeys`) are merged into `android.request.availableSessionKeys`,
    which the HyperOS cameraserver filters the session parameters by (`cameraClient`, `shootingMode`).
- Build: `scripts/seccam_build.sh DEVICE` (sources and frozen AIDL interfaces pinned in
  `scripts/dependencies.sh`, `HYOS_SECCAM_*`; the vendor `android.hardware.camera.device/provider-V2-ndk` libraries
  are linked); result in `out/seccam/DEVICE/current/vendor/lib64/`.
- Vendor pieces: the library in `/vendor/lib64`, `ICameraProvider/internal/1` (version 2) in a VINTF fragment,
  `interface aidl ...ICameraProvider/internal/1` in the provider's init rc and
  `android.hardware.camera.provider.ICameraProvider/internal/1 u:object_r:hal_camera_service:s0` in
  `vendor_service_contexts`.

State and tests: `docs/face-unlock.md`.
