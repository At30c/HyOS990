# LineageOS Samsung camera provider for the face unlock (Exynos 9611)

`scripts/camera_provider_build.sh` rebuilds `android.hardware.camera.provider-service.samsung`, the AIDL camera provider
of the LineageOS Exynos 9611 vendors (`hardware/samsung` `aidl/camera`, The LineageOS Project, Apache-2.0, with the AOSP
camera common helpers of `hardware/interfaces`), as one executable that includes the device and session classes, for
the Samsung face unlock (`docs/face-unlock.md`). It replaces the vendor's provider binary; the vendor's
`camera.device-impl.samsung.so` is left unused.

- `flags-<device>.txt`: the `samsungCameraVars` of the device tree as compile definitions (they change the camera3
  structures shared with the Samsung HAL), one per line.
- `patches/0001-camera-module-samsung-session-keys.patch` (`CameraModule.cpp`): the Samsung session keys
  (`samsung.android.request.availableSessionKeys`) merged into `android.request.availableSessionKeys`, which the HyperOS
  cameraserver uses to filter the session parameters it passes to the HAL (same change as `modules/exynos990/seccam`
  `0004`).
- `patches/0002-session-secure-face-usage.patch` (`CameraDeviceSession.cpp`): no CPU usage on the output streams of the
  secure face shot modes 22 and 23, whose protected buffers cannot be mapped (the usage part of `seccam` `0003`).
- `patches/0003-handle-importer-without-hidl-mapper.patch` (`HandleImporter.cpp`): the AIDL plane layout types included
  directly instead of `gralloctypes/Gralloc4.h`, which needs the HIDL mapper 4.0 headers (the include part of `seccam`
  `0002`; this vendor's libui has the SMPTE 2094-50 calls, so they stay).

Sources and AIDL interfaces are pinned in `scripts/dependencies.sh` (`HYOS_SECCAM_SOURCE_PROJECTS`,
`HYOS_CAMERA_PROVIDER_AIDL`).
