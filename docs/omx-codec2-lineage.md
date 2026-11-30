# LineageOS OpenMAX and Codec2 on the port

## Why

The user asked to bring LineageOS's Codec2, OMX and lights components into the port, because
the Samsung codecs were causing problems, and to build them from the LineageOS tree. The
lights part is in [lights-lineage.md](lights-lineage.md). This document covers media.

## What LineageOS 24.0 does on the S20+ (checked on 24/11/2026)

From the official `lineage-24.0-20261121-nightly-y2s` vendor
(`out/extract/lineage/y2s/lineage-24.0-20261121/vendor/`) and `universal9830-common`
(`lineage-24.0`, `device-common.mk` "Media"):

- **Codec2:** no vendor Codec2 HAL, no `media_codecs_c2*.xml` and no Codec2 seccomp policy.
  Everything except hardware video uses the Google software Codec2 of the
  `com.android.media.swcodec` APEX, which HyperOS already ships.
- **OMX:** `libExynosOMX_Core`, `libExynosOMX_Resourcemanager`, `libstagefrighthw` and 13
  `libOMX.Exynos.*` components, built from `hardware/samsung_slsi-linaro/openmax` and
  `exynos/libstagefrighthw`. Its `media_codecs.xml` declares the same `OMX.Exynos.*` list as the
  Samsung one (including the `.secure` decoders) plus includes of Google XMLs.

## Codec2: Samsung software Codec2 disabled

`remove.txt` of `vendor/LineageOS` removes the RC of
`samsung.software.media.c2@1.0-service`, its VINTF fragment (`android.hardware.media.c2`),
`media_codecs_c2_sec*.xml`, both Dolby C2 XMLs and both Samsung Codec2 seccomp policies. The
binaries stay on disk. The `codec2/` part checks that no RC starts the service, no manifest
declares `android.hardware.media.c2` and no XML declares `c2.sec.*` or `c2.dolby.*`.
`media_codecs_performance_c2.xml` (performance points of the `c2.android.*` codecs) stays. The
`codec2/` part removes from `media_codecs_performance.xml` the blocks of the Samsung-only
codecs (`OMX.SEC.*` software decoders, `c2.sec.*`, `c2.dolby.*`), which yields a file
byte-identical to the LineageOS 24.0 one (CRLF kept).

Codecs lost (only the Samsung store had them): APE, QCELP/EVRC (decode and encode), WMA,
WMV7/8, MP43, IMA ADPCM, VC-1 software and Dolby AC-4/E-AC-3 decoding
(`libcodec2_soft_ac4dec`/`eac3dec`, loaded by `libSecC2ComponentStore`). Dolby audio
post-processing (DAX3 and the `vendor/HyperOS Dolby control` module) is a separate effect and
is not affected. Video in E-AC-3/AC-4 only plays without audio. To go back, delete the Codec2
lines of `remove.txt`: the `vendor/Samsung multimedia compatibility` module (priority 35) still
fixes the `mremap` rule of the Samsung policy, before the removal.

## OMX built from source (`scripts/omx_build.sh`)

```bash
bash scripts/omx_build.sh y2slte          # result in out/omx/y2slte/current
```

1. Pinned partial checkouts in `out/tools/omx-lineage/src/` (catalog
   `HYOS_OMX_SOURCE_PROJECTS`): LineageOS `hardware/samsung_slsi-linaro` `openmax`
   (`a1fd632b`), `exynos` (`e9816cf6`, headers, `libexynosgraphicbuffer/include`,
   `libstagefrighthw`, `videoapi`) and `graphics` (`9a7e6638`, `libion` headers), all
   `lineage-24.0`; and the Android 11 (`lineage-18.1`) headers of `frameworks/native`,
   `system/core`, `frameworks/av` (foundation), `hardware/libhardware` and `system/libhidl`.
   The Android 11 headers give the C++ ABI of the VNDK v30 `libui`, `libutils`,
   `libstagefright_foundation` and `libhidlbase` the libraries link.
2. Kernel UAPI headers (Soong's `device_kernel_headers`): `videodev2*.h`, `v4l2-*.h`,
   `media.h`, `ion.h` and `dma-buf.h` of the kernel the port ships
   (`out/kernel/build-extremekrnl/<target>/usr/include`, or `--kernel-headers`). They differ
   from the generic copy in `exynos/kernel-4.19-headers` (SBWC macros, 10-bit stride).
   The rest of `linux/` and `asm/` come from the NDK: mixing the 4.19 `linux/mman.h` with the
   NDK `asm-generic` loses `MAP_SHARED`.
3. Generated headers: HIDL `android.hidl.safe_union@1.0` and
   `android.hardware.graphics.common@1.0/1.1/1.2` with the audio build's `hidl-gen`, and the
   NDK headers of the frozen stable AIDL `android.hardware.graphics.common` V1 (without
   `HardwareBuffer`, which imports `android.hardware.common`), both included by the Android 11
   `ui/GraphicTypes.h`.
4. `scripts/soong_eval.pl` (ours, Perl) evaluates the original `Android.bp` files, resolving
   `select(soong_config_variable(...))` with `configs/omx/exynos990.conf`, the transcription
   of `BoardConfig9830.mk`, `BoardConfigCommon.mk`, `openmax.mk` and `gralloc3.mk`. It accepts
   only the syntax those trees use and stops on anything else. MPEG2 is built by Soong but not
   installed by LineageOS, so it is not built here.
5. `configs/omx/CMakeLists.txt` maps the Soong properties to CMake and adds the vendor
   defaults: ARM32, NDK r25c API 30, `_LIBCPP_ABI_NAMESPACE=__1` with the VNDK `libc++.so`,
   no exceptions/RTTI, `--no-undefined`. Static libraries come first on the link line as in
   Soong, so each library carries its own OSAL copy; `--as-needed` drops the shared
   dependencies the static libraries bring but the library does not use.
   `__ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__` lets the API 31 inline helpers of the Binder NDK
   headers compile; the audit refuses any weak reference that stays unresolved.
6. Static audit: ELF32 ARM, no RPATH/RUNPATH or `libc++_shared`, every `DT_NEEDED` in the
   built set, the port vendor, the VNDK APEX, the system or the runtime APEX Bionic, and every
   undefined symbol (global or weak) exported by them.
7. Publication with `SHA256SUMS`, `BUILD-INPUTS.sha256`, `LINK-INPUTS.sha256`, `ORIGIN.txt`
   and the notices.

Compared with the official LineageOS 24.0 binaries, the 16 libraries export exactly the same
symbols. Their `DT_NEEDED` lists are a subset (unused `libm`, `libutils`, `libc++`,
`libbinder`, `libui`... dropped by `--as-needed`). Like LineageOS, the core is built with
`DISABLE_SECURE_CODEC` (`BOARD_USE_NON_DRM_CODEC_ONLY` unset): the `.secure` components are not
registered, so Widevine L1 secure decoding is not expected to work.

## Port integration

The `omx/` part of `vendor/LineageOS` builds when `BUILD-INPUTS.sha256` is missing or stale,
checks `SHA256SUMS` and replaces the 16 Samsung libraries of the same names in `vendor/lib`
and `vendor/lib/omx` (it refuses a name the Samsung vendor does not ship, which would need new
`fs_config`/contexts). The Samsung OMX service, its RC (task profiles adjusted by
`vendor/Samsung multimedia compatibility`), the mediacodec seccomp extension and
`media_codecs.xml` stay. Origin and notices go to `vendor/etc/lineage-omx/`.

## Limits and pending items

- Not tested on the device: OMX service start, component loading, hardware decoding and
  encoding, the Google software Codec2 taking over audio, seccomp of the new libraries.
- The Samsung OMX service binary (`libstagefright_omx_vendor`) is kept: LineageOS builds its
  own from `frameworks/av`, which would need the whole `libstagefright_omx` closure.
- No `.secure` OMX components (as on LineageOS).
