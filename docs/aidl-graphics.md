# AIDL graphics chain in HyOS990

Update from 16/11/2026. Original source: At30c, import recorded in
`modules/exynos990/README.md`; GPL-3.0-or-later, with AOSP interfaces and headers under
Apache-2.0. The legacy UN1CA scripts are kept as reference; the integration uses
`scripts/graphics_build.sh` and `configs/graphics/CMakeLists.txt`.

## Build and integrate

```bash
bash scripts/graphics_build.sh y2slte --install
```

It also accepts `y2s`, `--jobs N`, `--port-dir FOLDER` and `--output FOLDER`. Without
`--install`, it only builds/publishes. `--stage install` installs the existing publication.
Direct installation calls go through the patches stage to register files, modes and contexts
in the images, without sudo or flash.

The module `vendor/AIDL graphics`, enabled for both targets, runs in the patches stage after
VNDK. It builds if the result is missing or if the sources/recipes/headers recorded in
BUILD-INPUTS.sha256 change. A new publication takes part in the module's incremental hash.
Everything generated lives in `out/graphics/<target>/`:

- `generated/`: NDK sources/headers generated for the allocator and Composer;
- `arm64-api33/`: reusable CMake/Ninja objects;
- `runtime/`: libraries extracted from the APEXes for static checking;
- `resultado.XXXXXX/`: completed publication with vendor, origin, licenses and hashes;
- `current`: pointer to the last approved publication;
- `logs/`: output per step and symbol reports; general log in out/logs/graphics_build.

Generation reuses inputs with the same hash and source count. CMake/Ninja keep the objects;
generation is redone when the AIDL files or parameters change.

## Components

Built for ELF64/AArch64:

| Artifact | Role |
|---|---|
| android.hardware.graphics.allocator-V2-service.exynos990 | AIDL V2 allocator |
| mapper.exynos990_compat.so | Stable-C mapper on top of Gralloc1 |
| libexynos990_graphics_compat.so | Shared Gralloc backend |
| android.hardware.graphics.composer3-service.exynos990 | AIDL V5 Composer service |
| libexynos990_composer3_contract.so | Composer contract and HWC2 backend |
| libcomposer3_cxxshim.so | libc++ fatal helper required by the new runtime with the old VNDK |

Four AIDL NDK runtimes come from the HyperOS base itself: Composer3 V5, graphics common V7,
hardware common V2 and DRM common V1. The private copy of the Composer runtime receives a
DT_NEEDED on the helper; no original runtime is changed. Our own binaries use the NDK's
static libc++, without replacing the global libc++. There are checks for architecture,
absence of RPATH/RUNPATH/libc++_shared and linking with --no-undefined. The V5 hash matches
the one present in the runtime of the selected base; the allocator keeps the V2 hash of the
original module.

NDK r25c and AIDL33, already pinned in the catalog, are reused. The Binder headers come from
the pinned Lineage20/AOSP13 sources cataloged for audio; they are checked and protected by the
same shared lock. The native target is API 33 because these headers use Parcel operations
introduced in 31; this does not change the vendor's VNDK30 nor require changing the kernel.
The generated Binder code receives BINDER_STABILITY_SUPPORT and __ANDROID_VENDOR__ to mark
VINTF stability. The only warning disabled is the combination of anonymous enums in the flags
of the AIDL33-generated code in C++20. In hwc2_backend.cpp, the loop goes by const reference
to avoid a copy and the Clang 14 warning; the behavior of the queries is kept.

## Selection and SELinux

Installs the RC and VINTF fragments of the V2 allocator, native mapper and V5 Composer. The
HIDL Composer stays installed, with its RC disabled so it does not open another HWC. The HIDL
allocator and libGrallocMapperCamera.so remain available to the camera; the Samsung Mali,
Gralloc1 and HWC2 drivers are kept. The trace is installed disabled. The property
camera_mpp=1 keeps the module's original selection.

The executables use the existing Samsung graphics domains. The mapper/shared backend receive
same_process_hal_file; the vendor_service_contexts table registers mapper/exynos990_compat and
provides a fallback for the AIDL services when they are not in the platform table. The module
declares the image contexts and updates vendor_file_contexts. No broad allow rules nor
permissive domains are added. New AVCs on the device still need analysis.

## Checks and limits

Real build of the whole ARM64 chain. The static audit reads ro.vndk.version, opens the
matching VNDK APEX and the base Bionic runtime, supporting ext4 and EROFS payloads without
mounting/root. It checks DT_NEEDED and compares the strong symbols imported by the ten
published ELFs with the exports of the artifacts and the selected libraries. It does not
verify the resolution of linker namespaces at runtime, all transitive system dependencies or
the behavior of the HWC on the device.

The symbol listings use `LC_ALL=C` in both `sort` and `comm`. Without that, a rebuild of the
module failed with `comm: file 1 is not in sorted order` (localized message) during the `patches` stage. The
stabilized tool was rebuilt in `out/graphics/y2slte/resultado.VThw9w` and the chain completed
up to `images` in the routine `./build.sh y2slte --from base --to images --fast`.

`tests/test_graphics_install.sh` uses real artifacts in an isolated tree. Since 02/01/2027 it tests the
LineageOS vendor install (`install_lineage`) in a copy of the real port: allocator V2 and mapper
Stable-C over the vendor gralloc (gralloc 4 on the S20+), the HIDL gralloc and `vendor_sepolicy.cil`
kept, no Composer3 part, contexts added once, Stable-C symbols/Binder stability, reapplication, and
a vendor with the other gralloc or a corrupted result refused. Before, it tested the Samsung vendor
install (camera HIDL mapper, Composer/trace disabled), which no longer runs. Validation
of display groups remains in `tests/test_display_config_groups.sh`.

After integrating into the port, generate images and package with:

```bash
./build.sh y2slte images package
```

Build and integration do not prove boot, camera, rendering, refresh rates or the absence of
AVCs on the device. There is no automatic flash.

In this delivery the chain was built and installed in the real y2slte port. Contexts and
modes were checked; the camera mapper and the HIDL allocator RC stayed identical to the
Samsung originals. y2s is selectable, but did not have a separate full build. No
image/package or flash to the device was done. The apps stage was recomposed after patches
(signature/BPF). The resume kept the 16 modules; hashes of the 17 installed graphics files
were checked.

## Black screen with GPU composition (19/11/2026)

User report: the screen goes completely black when rendering certain things, and is entirely
black with "disable HW overlays" until the option is turned off.

**Capture** (read only via ADB) in `out/diagnostics/composer-preto.20261119T035953/`: full
logcat, `dumpsys SurfaceFlinger` and properties. In the running Composer (PID 7006):

- 360× `configureOverlay:: ExynosCompositionInfo(1) has invalid data, handle(0x0)`: the client
  composition (GPU, type 1) reaches `present` without a buffer;
- 296× `WIN_CONFIG error: has no buffer window` and `presentDisplay:: fail to deliver
  win_config (-22)`: the display driver rejects the frame, which does not appear;
- the errors come in bursts; in `dumpsys` all layers were `CLIENT`
  (`usesClientComposition=true`, color matrix active, composition prediction `DISABLED`).
  With HW overlays disabled everything is composed by the GPU, which is why the whole screen
  goes black;
- no `Composer3Bridge` message: the HWC2 `present` returns success even with the frame
  rejected, and resolution of the client target slot did not fail.

**Cause in the Exynos HWC2** (vendor `libexynosdisplay.so`, disassembled):
`ExynosDisplay::setClientTarget` (`0x41e2c`) tests `[display+0x74c]` and, if it is zero, only
closes the fence and returns **without storing the buffer**. That field is the client
composition's `mHasCompositionLayer`, set by `ExynosDisplay::addClientCompositionLayer`
(`0x4415c`) inside `validate`, and `validate` resets the composition information. So the HWC2
only accepts the client target between a `validate` that chose the GPU and the next
`validate` — the order already recorded in this module: `validate -> clientTarget ->
acceptDisplayChanges -> present`.

**Defect in the bridge:** `applyDisplayCommand` delivered the client target at the start of
the command, before a `validate` of the same command, and did not redeliver it if a later
`validate` (same command or the next one) erased it. `MiSurfaceFlinger` logs
`privacy mode changed: -1 -> 0` before each rejected frame (the `IMiHwcExtension` extension
is missing, so the change repeats on every frame); the relation to an extra `validate` is a
hypothesis, not proven.

**Fix** in `src/composer3_contract.cpp`: the received client target is kept (slot handle,
dataspace and a copy of the fence) and `flushClientTarget()` delivers it right before each
`acceptDisplayChanges` and each `present`, if it has not yet been delivered after the last
`validate` (`noteValidate()`). The fence is duplicated on each delivery because the HWC2
takes ownership; the target is discarded after `present` and in the destructor. A
`setClientTarget` failure is now logged (`Composer3Bridge: setClientTarget status=...`).

**Checks:** `bash scripts/graphics_build.sh y2slte --output out/tmp/graphics-clienttarget`
built the artifacts without warnings, with the new message in `libcomposer3_cxxshim.so`.
**Not tested on the device**: the new vendor has to be generated and installed. The fix does
not address the missing Xiaomi extension (`IMiHwcExtension`, see
`docs/mihwcextension-passblur.md`).

### HDR10 and HDR10+ validation on y2s/y2slte

The port declares the Samsung HEVC decoder `OMX.Exynos.hevc.dec` and keeps
`SEC_FLOATING_FEATURE_MMFW_SUPPORT_HDR10PLUS_PLAYBACK`. Composer3 queries the capabilities of
the Exynos HWC2 and forwards the static and dynamic metadata per frame. The Samsung library
contains HDR10+ paths and conversion to HDR10. The bridge code tolerates rejection of the
metadata by the HWC2, so error-free playback alone does not prove HDR10+.

The earlier `dumpsys display` in `out/diagnostics/brilho.9t8rMs/display.txt` lists the
general types `[1, 2, 3, 4]`, but the physical modes show the list empty. There is no proof
yet of the path used during playback.

With the device connected, play in the same player a HEVC Main10 HDR10 clip and another
HDR10+ clip with SMPTE ST 2094-40 metadata. During each playback, collect
`adb shell dumpsys display`, `adb shell dumpsys SurfaceFlinger`,
`adb shell dumpsys media.codec` and `adb logcat -d -b all`. Check the instantiated codec, the
BT.2020/PQ layer and, for HDR10+, the acceptance of the dynamic metadata by the
Composer/HWC2. If the capture cannot distinguish acceptance from the fallback to HDR10,
instrument the metadata call before concluding.

ADB test completed in `out/diagnostics/hdr-y2s.31SviV/`, with both clips in the local Xiaomi
player. Both used `OMX.Exynos.hevc.dec`. SurfaceFlinger logged BT.2020/PQ with metadata mask 3
for HDR10 and 7 for HDR10+. In the second clip, the decoder logged
`setHDR10PlusInfoForFramework`; the file was checked with ffprobe for SMPTE ST 2094-40. The
HWC reported `hdr10plus=true hdr10=true hlg=true dv=false metadata=7`. The capture proves that
the dynamic metadata reaches SurfaceFlinger. The final effect of this metadata on the panel is
still pending instrumentation or measurement.

After the visual report, analysis of the first 24 frames of the original HDR10+ clip found an
average luma of 64, black level in limited-range 10-bit HEVC. The original HDR10 was a
synthetic color pattern. The repetition used four identical neutral bands in both formats,
with identical pixels in the first 12 frames checked. On the device, both clips were composed
as `DEVICE` in BT.2020/PQ. The masks stayed at 3 and 7. The visual comparison of the bands on
the panel is pending.

In the attempt to verify the LUT in hardware, the DPP code confirmed that `CONFIG_HDR10P` is
only triggered on a compatible channel and that MCD L5 is the block that writes the dynamic
table. The DECON dump with the HDR10 clip showed DPP5, but the MCD dump is disabled in the
code of that path. The USB connection dropped before the second capture. The evidence still
does not distinguish HDR10+ applied in hardware from a fallback to HDR10.

After ADB came back, `dmesg-ramoops-0` confirmed a kernel panic in the context of the `cat`
process during the test. The preserved record starts at the process listing and does not
contain the initial exception or the stack. The DECON dump is the main suspect and was removed
from the test procedure. The pstore capture is in `out/diagnostics/hdr-y2s.31SviV/`.

In the retest, temporary uprobes on the Samsung function `hdr10plus_meta2lut` recorded 100
complete calls from the Exynos Composer with the HDR10+ clip and zero with the HDR10 control.
The HDR10+ layer stayed in `DEVICE` composition, in BT.2020/PQ, with mask 7. The device stayed
up and the probes were removed. This confirms that the Composer processes the dynamic metadata
through the LUT conversion path. The writing of the MCD L5 registers still lacks
confirmation. Captures `m2l-*.trace` and `reteste-*-sf.txt` in the same folder.

The installed kernel does not provide kprobes, the function tracer or `/dev/mem`. To measure
the missing step, `out/diagnostics/hdr-y2s.31SviV/hdr10plus-mcd-l5.patch` was prepared,
outside the normal series. The probe logs the completion of the 40 MMIO writes of the dynamic
LUT to MCD L5, rate-limited and without any additional read. `git apply --check` passed on
the selected ExtremeKRNL tree. Running the probe requires booting a diagnostic kernel and
repeating HDR10 as the control followed by HDR10+. The message expected only for the second
clip is `HyOS990: HDR10+ LUT gravada no MCD L5`. That record confirms that the driver
programmed the block, without measuring the panel's luminance.

### Second round: lost client target handles (19/11/2026)

The user reported that the first fix was not enough. With root in `shell`, the new bridge was
tested live without generating an image: a temporary `mount --bind` (gone on reboot) of a
recompiled `libexynos990_composer3_contract.so` over the vendor one, followed by
`setprop ctl.restart vendor.graphics.composer3-exynos990`. Captures in
`out/diagnostics/composer-preto2.20261119T191431/`.

- The installed vendor was already the one with the first fix (SHA-256 `e9321f89…` equal to
  the port). What remained was `clientTarget unresolved` + `apply display failed status=4` +
  `present failed BAD_PARAMETER` in SurfaceFlinger.
- Disassembly: `ExynosCompositionInfo::initializeInfos` (`0x3884c`) zeroes `+0x684`
  (`mHasCompositionLayer`, `display+0x74c`) and `+0x690` (where `setTargetBuffer` stores the
  buffer): every `validate` erases the client target, confirmed.
- Temporary tracing showed SurfaceFlinger sending the handle only for slot 0; slots 2 and 1
  always arrived without a handle (`cached=1`), from their first appearance. The first two
  GPU frames reached the HWC with no client target at all.
- **Cause:** in `presentOrValidate`, when `validate` reported no *changes*, the bridge
  presented right away, even with `CLIENT` layers requested by SurfaceFlinger itself (HW
  overlays disabled, blur, panels). SurfaceFlinger received `Presented`, composed anyway and
  wrote the client target with a handle into a queue that would only be sent on the next
  frame, where it was overwritten: the slot handle was lost forever. Result: two out of three
  GPU frames failed (artifacts in everything that uses overlays).

**Fixes** in `src/composer3_contract.cpp`:
1. `presentOrValidate` also answers `Validated` when some layer has a requested `CLIENT`
   composition (record `requested_composition_`, written in `setLayerCompositionType` and
   cleared in `destroyLayer`), as AOSP does;
2. the client target is resolved and stored before the layers (a layer error in the same
   command no longer loses the handle);
3. the last client target is kept between frames and redelivered, without a fence, when a
   `validate` erases it and SurfaceFlinger does not send another (reused composition); the
   redelivery looks up the current handle of the slot in the cache, never a retired pointer;
4. dedicated logging of the unresolved slot (`clientTarget unresolved ... cached=N`, up to
   256).

**Live check:** with the final version, no `unresolved`, no `present failed` and no
`invalid data` in the tests with forced GPU and gestures; the user confirmed that the black
screen and the artifacts were gone. Animations remained slow: the SurfaceFlinger counters
showed 18 dropped frames (HWC and GPU) in a horizontal swipe of the home screen and none in
the notification shade, and the GPU stayed almost all the time at 156 MHz (max 800 MHz)
during the animation. This is a GPU boosting issue (performance hints rejected by the power
HAL), separate from the Composer; not handled yet. The Exynos HWC does not apply a full-screen
color matrix (`setColorTransform` only stores the type and forces GPU in `validate`), so the
bridge still does not forward it.

## Mapper metadata for the Xiaomi MIVI camera (05/12/2026)

`src/mapper.cpp` (Stable-C mapper, `AIMAPPER_VERSION_5`) changed for the MIVI camera work
(`docs/micam-adapter.md`):

- `getStandardMetadata` also answers a valid raw handle that was not imported by this mapper
  (read-only; the gralloc getters validate the private handle). The MIVI algorithm engine asks
  the size and layout of camera buffers it never imported. Metadata set on an imported buffer
  is still answered only for that buffer; imported buffers follow the same path as before.
- `ALLOCATION_SIZE` returns the real DMA-BUF size when the whole image is one fd (one fd, or two
  with the second being the Exynos metadata buffer of at most 4 KiB). The old estimate
  (stride x bytes per pixel x height, i.e. stride x 2 x height for YUV) is larger than a YUV
  allocation, and the engine's mapping of that length failed. Other handles keep the estimate.
- `ALLOCATION_SIZE` of an Exynos NV12M buffer (0x105: luma fd, chroma fd, metadata fd) is the
  luma DMA-BUF's own size (06/12/2026). The MIVI recording stream uses that format
  (`micam_adapter` `record_format.cpp`), and the MIVI engine maps `data[0]` only with that length;
  the estimate ran past the end of the luma buffer and the mapping failed. The mapper then keeps
  a duplicate of the chroma fd (at most 16 buffers) under the luma DMA-BUF's name (as
  `/proc/self/fd` and `/proc/self/maps` show it), and exports
  `hyos_mapper_nv12m_chroma(name, &fd, &bytes, &stride)`, through which the MIVI scaler in the
  same process maps the chroma it writes. Tested on the device: the HyperOS camera app recorded
  720p HEVC (`docs/micam-adapter.md`).

Checked: `scripts/graphics_build.sh` (static symbol audit), `tests/test_graphics_install.sh`, and
the MIVI test kit on the device with this mapper in the test process (live preview, no crash).
The system-wide mapper on the device was not replaced yet: it changes with the next image.

Open, not changed: the AIDL allocator returns the gralloc1 `getStride` to BufferQueue (1472 for a
1440x1080 NV21 preview buffer), while the buffer and the private handle use 1440. Clients that
compute the chroma offset as stride x height (the MIVI engine) overrun the buffer.

## AFBC and the LineageOS gralloc blobs (20/12/2026)

The LineageOS `gralloc.universal990` (S20+) and `gralloc.universal9611` (M21s) are the same Arm Mali gralloc code base: the
64-bit internal (+0x48) and alloc (+0x50) formats keep the base format in the low word and the AFBC flags in bits 32..37
(`validate_lock_input_parameters` refuses a lock when bit 32 of +0x50 is set; `get_supported_format` clears bits 32/33/34/35 for
BASIC/SPLITBLK/WIDEBLK/TILED_HEADERS; names from Arm's `mali_gralloc_formats.h`, Apache-2.0). They pick AFBC only for GPU-only
buffers: on the M21s usage 0x300 gives `0x0000000100000001` (RGBA_8888 + AFBC_BASIC), 0xb00 and 0x20000300 (private bit 29,
NO_AFBC) give `0x1`.

- Allocator (committed): `ro.vendor.hyos.gralloc.no_gpu_only_afbc=1` makes GPU-only requests linear. Set by the exynos9611
  platform only, because the Mali-G72 Vulkan driver cannot sample an imported AFBC AHardwareBuffer (HyperOS launcher PassBlur).
- Mapper (pending): `y2sDrmModifier()` treats `0x0000000100000001` as linear (the high word was read as a harmless extension;
  the low-word AFBC bits 16..24 came from the earlier Samsung stock gralloc), so PIXEL_FORMAT_MODIFIER says 0 for AFBC buffers
  of the LineageOS blobs on both devices. A decoder for bits 32..37 was written and tested on the M21s (it then reported
  `0x0800000000000011`, AFBC 16x16 + YTR), but it does not help the G72 (zeros instead of garbage) and it changes what the S20+
  clients receive, so it was not committed; test it on the S20+ first.

## The chain over gralloc 4 (bases 0.4.1, 23/12/2026)

The LineageOS 24.0 nightlies of the Exynos 990 moved on 28-29/11/2026 from the gralloc1 module (`gralloc.universal990`) to
Arm's HIDL gralloc 4.0 (`android.hardware.graphics.allocator@4.0-impl.so` with its 4.0 service, and the passthrough
`android.hardware.graphics.mapper@4.0-impl.so`). On the first image of that vendor (0.4.0, 19/12 nightly) the chain stepped
aside and the HyperOS libui used the HIDL allocator and mapper. The display worked, but the camera did not open: the Xiaomi
MIVI core (`libmicamera_hal_core`, `mihal::MiGrallocMapper::loadMapperHandle`) calls `AServiceManager_waitForService` for
`android.hardware.graphics.allocator.IAllocator/default` and waits for ever, so cameraserver kept 0 cameras (backtrace of
22/12). The owner chose to rebuild the chain over the HIDL 4.0 libraries.

`modules/exynos990/graphics_aidl/src/gralloc4/`:

- `backend4.h`: the interface both pieces use, in plain C++ types (the results are `mapper@4.0::Error` values, which have
  the same numbers as `AIMapper_Error`).
- `hidl4_backend.cpp`: that interface over Arm's libraries loaded in the process, like the passthrough HIDL transport does
  (`dlopen` of the `-impl` library, `HIDL_FETCH_IMapper`/`HIDL_FETCH_IAllocator`), without hwservicemanager. Allocation is
  `createDescriptor` (mapper) then `allocate` (allocator); the handles are cloned out of the HIDL callback.
- `mapper4.cpp`: the Stable-C mapper (`mapper.exynos990_compat.so`, `AIMapper` version 5, `ANDROID_HAL_STABLEC_VERSION`).
  Every call goes to Arm's mapper with the same meaning, and the metadata bytes pass through: the gralloc 4 encoding
  (`encodeMetadata`: the MetadataType header, then the value) is the Stable-C one. It adds what gralloc 4 lacks or what the
  gralloc1 mapper gave the MIVI camera: STRIDE (not a gralloc 4 type) from the first plane of PLANE_LAYOUTS (row pitch over
  bytes per sample); read-only queries and metadata writes on a raw handle not imported here go through a temporary import;
  ALLOCATION_SIZE is at most the DMA-BUF in `data[0]` (the MIVI engine maps `data[0]` with it; Exynos NV12M keeps only the
  luma there); an all-zero lock region locks the whole buffer; the acquire fence is always closed (AIMapper owns it, HIDL
  borrows it); flush waits for its fence (AIMapper has none).
- `allocator4_service.cpp` with `allocator4_logic.h`: the AIDL allocator V2 service. `allocate2` turns the
  `BufferDescriptorInfo` into the mapper 4.0 one (name up to its NUL; additional options are UNSUPPORTED, gralloc 4 has
  none; the `ro.vendor.hyos.gralloc.no_gpu_only_afbc` rule of the gralloc1 allocator kept); `allocate` (V1) passes a
  mapper 4.0 descriptor through; `isSupported` asks the mapper; the suffix stays `exynos990_compat`. The HIDL allocator 4.0
  service keeps running.

With the AIDL allocator declared, the HyperOS libui (system and rodin's in the camera service) uses Gralloc5 with this mapper
in every process, as it did over gralloc1 until 0.3.3. The Composer stays the LineageOS HWC3.

Build (`scripts/graphics_build.sh`, chosen when the port's vendor has the two `-impl` libraries and no gralloc1 module;
`GRALLOC` = 4 in the result): the `.hal` files of `graphics/mapper/4.0`, `allocator/4.0` and `common/1.0`-`1.2` from LineageOS
`hardware/interfaces` at the boot control commit (`HYOS_GRAPHICS4_SOURCE_PROJECTS`), headers from the audio build's hidl-gen,
then `configs/graphics/gralloc4/CMakeLists.txt`: the NDK clang with the platform libc++ ABI (`_LIBCPP_ABI_NAMESPACE=__1`,
`-nostdlib++`) against the vendor's `libc++`, `libhidlbase`, `libutils`, `libcutils` and the system's `liblog` and
`libbinder_ndk`, because the HIDL callbacks are `std::function` objects that cross into Arm's libraries (as the audio and
gatekeeper HALs). The mapper needs only `libhidlbase libutils libcutils liblog libc++` (a subset of what Arm's mapper itself
needs, so it loads wherever that one does) and exports only `AIMapper_loadIMapper` and `ANDROID_HAL_STABLEC_VERSION`; no
`__ndk1` symbol. `vendor/AIDL graphics` installs it on either gralloc and rebuilds when the result was built for the other.

Checks on the PC:

- `tests/gralloc4_test.cpp` (built and run by `graphics_build.sh`): the mapper over a fake backend that behaves like Arm's
  where it matters (refuses handles it did not import, gralloc 4 encoding, no STRIDE, ALLOCATION_SIZE of the whole
  allocation, memfd buffers of the real sizes) for YCbCr_420_888, Exynos NV12M (0x105, two fds), RAW16, BLOB, RGBA_8888 and
  RAW10: PLANE_LAYOUTS and PIXEL_FORMAT_REQUESTED unchanged byte for byte; STRIDE 1984/1920/4032/1048576/1088 and
  unsupported for RAW10; NV12M ALLOCATION_SIZE the luma DMA-BUF, the others unchanged; raw handles answered through
  temporary imports, all freed; DATASPACE set on a raw handle seen on the imported one; all-zero region, region and inverted
  region locks with the fence closed in every case; release and flush fences; transport size, reserved region, the static
  supported list with STRIDE added, dumps; the allocator request translation and error mapping. PASS.
- The ARM64 build links with `--no-undefined` and the static symbol audit resolves every import in the port's vendor and system.

On the device (not run yet; tonight, after installing 0.4.1): `hyos_gralloc4_check` (published in the result's `test/`,
not installed) allocates RGBA_8888 (GPU+CPU and GPU only), YCbCr_420_888, NV21, Exynos NV12M, RAW16, BLOB and
IMPLEMENTATION_DEFINED through the service, imports them with the installed mapper and checks WIDTH/HEIGHT/format, STRIDE
against AllocationResult, PLANE_LAYOUTS byte for byte against Arm's mapper on the same handle, ALLOCATION_SIZE, a raw-handle
query and a CPU write read back:

```bash
adb push out/graphics/y2slte-lineage/current/test/hyos_gralloc4_check /data/local/tmp/
adb shell su -c 'LD_LIBRARY_PATH=/vendor/lib64 /data/local/tmp/hyos_gralloc4_check'
adb shell service check android.hardware.graphics.allocator.IAllocator/default
adb shell dumpsys SurfaceFlinger | grep -i -m3 'gralloc\|mapper'
adb shell 'logcat -d -s HyosMapper4 HyosAllocator4 HyosGralloc4 | tail -20'
```
