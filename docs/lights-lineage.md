# LineageOS lights HAL built from source

## Why

The user asked to bring LineageOS's Codec2, OMX and lights components into the port, because the
Samsung components were causing problems, and to build them from the LineageOS tree rather than
copy binaries. The LineageOS 24.0 vendor build in `At30c/HyOS_LineVendor` no longer exists (the
repository was deleted, so the `vendor-32` artifact is gone too). The lights HAL is now built
locally with the pinned NDK, the same way as `scripts/graphics_build.sh`.

## What LineageOS 24.0 ships for the S20+ (checked on 24/11/2026)

Official build `lineage-24.0-20261121-nightly-y2s-signed.zip` (download.lineageos.org, SHA-256
`78ec9eb7066612d0933ab8fa9d2cb5524b7214e5921c25203588c64db22365d8`), kept in
`out/downloads/lineage/y2s/`. Its vendor (block OTA, EROFS, Android 17, SDK 37, no VNDK) was
extracted to `out/extract/lineage/y2s/lineage-24.0-20261121/vendor/`. The device tree
configuration (`android_device_samsung_universal9830-common`, `lineage-24.0`) is in
`out/analysis/lineage24-media/`.

- **Lights:** the official y2s vendor has **no lights HAL**. On LineageOS, display brightness
  goes through the HWC3 (`android.hardware.composer.hwc3-service.slsi`). The Samsung AIDL lights
  HAL (`hardware/samsung` `aidl/light`) exists in the LineageOS source and was built in the
  former `HyOS_LineVendor` run 45104826206; it is the one built here.
- **Codec2:** no vendor Codec2 HAL. Hardware video goes through OMX; everything else uses the
  Google software Codec2 of the `com.android.media.swcodec` APEX, which HyperOS already ships.
  There is nothing to build for "LineageOS Codec2": the equivalent, removing the Samsung
  `samsung.software.media.c2@1.0-service`, is done (see [omx-codec2-lineage.md](omx-codec2-lineage.md)).
- **OMX:** `android.hardware.media.omx@1.0-service` (ARM32) plus `libExynosOMX_*`,
  `libOMX.Exynos.*` and `libstagefrighthw` (32 and 64 bits), built from
  `hardware/samsung_slsi-linaro/openmax`; RC with `task_profiles ProcessCapacityHigh` and the
  `audio` group. Built from source since 24/11 (see [omx-codec2-lineage.md](omx-codec2-lineage.md)).

## The build (`scripts/lights_build.sh`)

```bash
bash scripts/lights_build.sh y2slte          # result in out/lights/y2slte/current
```

1. Pinned partial checkouts in `out/tools/lights-lineage/` (catalog
   `HYOS_LIGHTS_SOURCE_PROJECTS`): LineageOS `android_hardware_samsung` at
   `c2813c5373cf59a4d739df4dd6944d69c8e0de24` (`aidl/light`) and `android_hardware_interfaces`
   at `a0221f11248a924532444fc7de85d41998b9fe1e` (`light/aidl`).
2. Working copy with `patches/lights/0001-panel-brightness-divisor.patch` (ours).
3. NDK code of the frozen `android.hardware.light` V2 (hash
   `c7d3d941d303c70d1c22759a0b09e41930c1cddb`, checked against `.hash`), compiled into the
   binary, so no `-V2-ndk.so` is installed.
4. Link inputs: `libbase.so` and `libc++.so` from the port's VNDK v30 APEX, `libbinder_ndk.so`
   and `liblog.so` (LLNDK) from the system. Same C++ ABI as the audio build
   (`_LIBCPP_ABI_NAMESPACE=__1`, `-nostdlib++`); API 33 (the Binder NDK headers need ≥ 31).
5. `configs/lights/CMakeLists.txt` mirrors the `cc_binary` of the `Android.bp`;
   `configs/lights/samsung_lights.h` is the device header (the mechanism LineageOS offers
   through `samsung_header_path_defaults`): panel nodes only, since the S20+ has neither touch
   keys nor a notification LED, and `PANEL_BRIGHTNESS_DIVISOR 100`.
6. Static audit: every `DT_NEEDED` resolves in the port vendor/VNDK/system/Bionic and every
   undefined symbol (118) is exported by them. Linker namespaces still need the device.
7. Publication with `SHA256SUMS`, `BUILD-INPUTS.sha256`, `LINK-INPUTS.sha256`, `ORIGIN.txt` and
   the NDK notices.

### Brightness scale

ExtremeKRNL's `CONFIG_ONEUI7_WORKAROUND` (and CIP patch `0020`) multiplies the value written
to `/sys/class/backlight/panel/brightness` by 100 after the first write
(`drivers/extremerom/fixups/brightness.c`). The panel maximum is 48600, so the usable sysfs
range is 0..486, the same one the SehLights bridge uses. LineageOS's HAL scales its 0..255 input
to `max_brightness`, which would go past the limit. The patch divides the scaled level by
`PANEL_BRIGHTNESS_DIVISOR` and keeps any lit input at 1 or more. The AOSP route has 256 steps,
coarser than the 0..486 of the Samsung extension. Since 24/11 the bridge passes the raw 0..486 level in
`flashOnMs` (marker `flashOffMs = 0x48594f53`) and `patches/lights/0002` writes it directly, so the
AOSP route has the same 487 steps (fix for visible steps and flicker in ramps).

## Port integration

- `lights/` part of `platforms/exynos990/port/vendor/LineageOS` (priority 80, after `system_ext/VNDK v30`, both targets; audio and Bluetooth run first in the same module):
  builds when `BUILD-INPUTS.sha256` is missing or stale, checks `SHA256SUMS`, refuses another
  `ILights` declaration or another `vendor.light-default` service, installs the binary (0755,
  `hal_light_default_exec`), its RC and the V2 VINTF fragment, and copies origin/notices to
  `vendor/etc/lineage-lights/`. `remove.txt` drops `lights-default-sec.rc` and
  `lights-default-sec.xml`: the Samsung binary stays on disk and no longer starts. The new
  service runs in the same `hal_light_default` domain, which already writes the backlight nodes
  (`sysfs_ss_writable`).
- `system/Samsung SehLights compatibility`: `HyosSehLights.setLightState` now calls
  `ILights.setLightState(id, state)` when the binder has no `ISehLights` extension, instead of
  throwing. With the Samsung HAL back, the extension route is used again.

## Limits and pending items

- Not tested on the device: service start, namespaces, SELinux, brightness range and the
  framework (HyperOS `LightsService`) using the AOSP route.
- During the boot animation the kernel does not multiply the first write, so that write is
  dimmer (the same applies to the bridge).
- D2TW, AOD and the fingerprint touch notice live in the same `services.jar` module and do not
  depend on the light HAL.
- Codec2 and OMX: see [omx-codec2-lineage.md](omx-codec2-lineage.md).
