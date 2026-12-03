# Exynos 990 modules

Source code of port components specific to the Exynos 990 (S20+, y2s).

## `graphics_aidl/`

Exynos 990 AIDL graphics stack for Android 17, created by the project author
(At30c): AIDL allocator v2 and Stable-C mapper on top of the original Gralloc1 and
AIDL Composer3 V5 on top of the original HWC2, with HD/FHD/QHD modes and HDR. Details in
`graphics_aidl/README.md`.

- **Origin:** the author's UN1CA fork, `At30c/ShitStockModOrSomething`, folder
  `platform/exynos990/patches/graphics_aidl`, commit `b11ead8` (2026-11-09).
  Copied on 2026-11-13 with `git archive`, only the 180 versioned files (without the
  generated `.build` folder), with no changes.
  On 2026-11-16, HyOS990 adapted composer3_contract.cpp and added
  src/display_config_groups.h to publish compact groups compatible with
  the Xiaomi filter; documentation and tests in graphics_aidl/README.md and
  tests/test_display_config_groups.sh. The original import remains attributed
  to At30c; these local adaptations now exist.
- **License:** the project author is the author of the module. Files derived from
  AOSP (`aidl/`, `composer/aidl/`, `include/android/`, `include/cutils/`,
  `include/hardware/`, `include/system/`) keep their original Apache-2.0 header.
- **Integrated into HyOS990 on 2026-11-16:** `scripts/graphics_build.sh` and
  `configs/graphics/CMakeLists.txt` build the ARM64 stack with the already
  cataloged NDK/AIDL, while `platforms/exynos990/port/vendor/AIDL graphics` records the installation.
  The original `build*.sh` scripts follow the UN1CA conventions (NDK in
  `ANDROID_NDK_ROOT` and system libraries in `out/target/y2s/work_dir`), and
  `customize.sh` uses the UN1CA module API.
  For use in this project, see `docs/aidl-graphics.md`. The loop in
  hwc2_backend.cpp was also adapted to a const reference, without changing the queries.
- The fork's prebuilt binaries (`prebuilts/exynos990/graphics_aidl/`) were not
  copied; the idea is to build them in the build.

## `sehradio_raw/`

Command-line client that sends a raw OEM request to the Samsung RIL through the HAL
`vendor.samsung.hardware.radio@2.0::ISehRadio` (`sendRequestRaw`, transaction 40, oneway),
as `SemTelephoneSDK.invokeOemRilRequestRaw` does in the Samsung apps, which HyperOS lacks.
Created on 2026-11-22 to re-enable the eSIM (see `docs/ims-esim.md`).

- **Origin:** HyOS990's own code. The transaction format was read from the proxy
  `BpHwSehRadio::_hidl_sendRequestRaw` of `vendor.samsung.hardware.radio@2.0.so`
  (Samsung Electronics, SM-G986B firmware); the commands, from the `SimSwitchManager` of the
  Samsung `TelephonyUI`. Uses the public interfaces of `libhidl`/`libhwbinder` (AOSP,
  Apache-2.0).
- **Build:** done by `platforms/exynos990/port/vendor/eSIM on slot 2/compile.sh` (installed as
  `vendor/bin/hyos_esim`). Manual build: audio group NDK r25c, target
  `aarch64-linux-android30`, `-D_LIBCPP_ABI_NAMESPACE=__1 -nostdlib++`, headers from
  `out/tools/audio-lineage/base-lineage-20.0` and `out/audio/y2slte/generated`, linked against
  `libhidlbase`, `libutils`, `liblog` and `libc++` from the device's `/system/lib64`. Output in
  `out/tools/sehradio_raw/`.
- **Usage (root):** `sehradio_raw slot2 15 14 00 06 01 XX`, with `XX` = `21` (SIM off),
  `10` (channel 2 to the eSIM), `11` (channel 2 to the physical tray), `20` (SIM on).
  `sehradio_raw --esim-boot` is the boot mode used by the `hyos_esim` service.
