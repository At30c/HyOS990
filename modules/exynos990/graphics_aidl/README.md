# Exynos 990 AIDL graphics stack (`graphics_aidl`)

## Use in HyOS990 — 2026-11-16

The integration now uses `bash scripts/graphics_build.sh y2slte --install`,
run from the HyOS990 root; it also accepts y2s. It builds the whole ARM64 stack,
with selection/RC/VINTF/contexts handled by the `vendor/AIDL graphics` module. The
legacy scripts below remain as a reference to the original project. A real build and
a static audit do not replace on-device testing. Details, tools, licenses and
limitations in `docs/aidl-graphics.md` at the HyOS990 root.

AIDL graphics stack module for the Galaxy S20+ (y2s) and S20 LTE (y2slte) on
Android 17. It places the AIDL allocator, mapper and Composer on top of the original
Exynos 990 drivers (Gralloc1 and HWC2), without replacing the Mali driver, the
native handle or the Samsung HWC. On other targets, the module does nothing.

It replaces the old `graphics_allocator_bridge`, `composer3_hwc2_bridge` and
`graphics_allocator_trace`.

## What is installed

`customize.sh` applies three steps, in this order (priority 40):

1. **AIDL allocator v2 + Stable-C mapper**
   - `bin/hw/android.hardware.graphics.allocator-V2-service.exynos990`, with its
     `.rc` and VINTF fragment;
   - `lib64/hw/mapper.exynos990_compat.so` and the shared library
     `lib64/libexynos990_graphics_compat.so`.

   The framework switches to the AIDL path. The original HIDL allocator stays
   available for the camera, and the vendor `libGrallocMapperCamera.so` is not
   replaced.
2. **AIDL Composer3 V5** on top of the original HWC2
   - `bin/hw/android.hardware.graphics.composer3-service.exynos990`,
     `lib64/libexynos990_composer3_contract.so` and its AIDL runtime, with the
     `.rc` files and the VINTF fragment.

   Exposes the native HD/FHD/QHD modes and HDR (HDR10, HDR10+ and HLG). The original
   HIDL Composer stays installed for rollback. Depends on the mapper from step 1.
3. **Allocator trace**: `vendor/bin/graphics_allocator_trace` with the service
   declared `disabled`. It is diagnostics only and does not run by itself.

The file and service SELinux contexts are added by the module itself.

## Build options

| Variable | Default | Effect |
|---|---|---|
| `EXYNOS990_AIDL_GRAPHICS` | `1` | `0` installs only the private mapper, without the global AIDL allocator (rollback) |
| `EXYNOS990_DISABLE_HIDL_ALLOCATOR` | `0` | `1` removes the HIDL allocator. The build refuses if `audit_hidl_retirement.sh` still finds direct HIDL clients, such as the camera |

## Layout

| Path | Contents |
|---|---|
| `customize.sh`, `module.prop` | module installation |
| `src/`, `include/` | code of the allocator, mapper, camera gralloc, Composer3, HWC2 backend and probes |
| `aidl/`, `composer/aidl/` | AOSP AIDL files used in the build |
| `vendor/` | `.rc`, VINTF and the trace script installed by the module |
| `docs/` | audits, reverse engineering, technical details and test logs |
| `prebuilts/exynos990/graphics_aidl/` (repository root) | installed binaries (`vendor/`), test probes (`test/`) and the KernelSU test zip |

## How to build the binaries

The binaries come prebuilt in `prebuilts/exynos990/graphics_aidl/`. Rebuilding is
only needed when the code changes. The scripts use the NDK
(`ANDROID_NDK_ROOT`) and the system libraries in
`out/target/y2s/work_dir`:

| Script | Produces |
|---|---|
| `build.sh` | allocator, mapper, shared library and probes |
| `build_composer_aidl.sh` | Composer3 contract (`libexynos990_composer3_contract.so`) |
| `build_composer_backend.sh` | test HWC2 backend and its probe |
| `build_composer_service.sh` | installable Composer3 service (calls `build_composer_aidl.sh`) |
| `build_composer_ksu_module.sh` | Composer3 test zip for KernelSU (id `composer3_hwc2_bridge`) |

## Verification

| Script | Purpose |
|---|---|
| `audit_graphics_stack.sh` | checks the module contracts, binaries and metadata without changing the image |
| `audit_hidl_retirement.sh [work_dir]` | lists the direct HIDL clients that still prevent removing the HIDL allocator |
| `audit_camera_driver_split.sh` | checks the split between the camera gralloc and the AIDL mapper |
| `decode_graphics_contracts.sh --brief` | static reading of the image's graphics contracts |
| `monitor_test.sh [iterations]` | on-device allocation, import, lock and release test over adb |

## Known limitations

### HyOS990 adaptation of the display groups (2026-11-16)

The Composer compacts the physical groups to identifiers from 0 to 255. The Xiaomi
filter reads only one byte of the default group; the Samsung groups 1440/1080/720 do
not work in that comparison. The mapping uses the resolution and the original group,
preserves distinct classes and does not depend on the enumeration order of the same
table. It does not change HAL IDs, resolution, VSYNC periods or DPI; it does not
advertise 120 Hz at QHD. When the HWC reports no group, the geometry is used to group
the modes.

getDisplayConfigurations and getDisplayAttribute use the same normalized cache;
physical commands keep sending the original IDs to the HWC. Published groups and
periods are recorded in the Composer3Bridge log. A new enumeration with a different
set of modes may change the compact numbers; they are not physical IDs.

Local test: `bash tests/test_display_config_groups.sh`. The full
composer3_contract.cpp file was also compiled as an ARM64 object with NDK 29 and
the AIDL Composer V5 headers. That is neither an on-device test of the service nor a
link of the full library. The later integration into HyOS990 is described at the
start of this document; this object test records the check made before the
full stack.

- The camera still uses the HIDL allocator and mapper. That is why the HIDL
  allocator cannot be removed.
- The camera compatibility gralloc
  (`test/libGrallocMapperCamera.compat.so`) is for testing only and is not installed.

## Documentation

- [`docs/TECHNICAL_DETAILS.md`](docs/TECHNICAL_DETAILS.md): internals of the
  allocator, the mapper and Composer3.
- [`docs/COMPOSER3_BRIDGE.md`](docs/COMPOSER3_BRIDGE.md): Composer3 bridge.
- The other audits and the driver reverse engineering are in `docs/`.

## License

This repository is a fork of [UN1CA](https://github.com/salvogiangri/UN1CA).

The graphics drivers in this module were created by At30c and are distributed under
the GNU GPL v3 or later (`GPL-3.0-or-later`, see `LICENSE` at the repository
root):

- Stable-C mapper (`src/mapper.cpp`);
- AIDL gralloc/allocator (`src/allocator_service.cpp`);
- camera gralloc (`src/camera_mapper_compat.cpp`);
- the backend and the contracts they share (`src/graphics_backend.cpp`,
  `src/metadata.h` and `include/exynos990/`).

Files copied from or derived from AOSP (`aidl/`, `composer/aidl/`,
`include/android/`, `include/cutils/`, `include/hardware/` and `include/system/`)
keep the original Apache-2.0 license stated in each file.
