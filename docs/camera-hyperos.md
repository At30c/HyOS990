# HyperOS camera app (MiuiCamera) on the Samsung camera HAL

Status (02/12/2026): work in progress. The camera module wrapper is built and was tested live on the
device; it is **not installed by any port module yet**. Photos still come out wrong (see "Capture
path"), and the way forward is a decision for the maintainer.

## The problem

MiuiCamera 6.7 (`/product/priv-app/MiuiCamera`) is written for the Xiaomi camera HAL (Qualcomm CamX
plus the Xiaomi "mivifwk"): about 650 Xiaomi vendor tags (`com.xiaomi.*`, `xiaomi.*`,
`org.codeaurora.*`) describe the lenses, the features and the per-capture settings. The Samsung
camera HAL publishes none of them, so before this work the app saw every camera without a role
(lenses not declared, no working front camera switch) and photos were wrong.

The Samsung HAL (LineageOS 24.0 y2s vendor, `camera.exynos990.so` behind the LineageOS AIDL
provider) exposes: 0 wide 12 MP (5.4 mm), 1 front 10 MP, 2 ultra wide 12 MP (2.2 mm), 3 and 5 front
crops, 4 ToF 640x480, 52 tele 64 MP (5.9 mm). There is no logical multi-camera.

## Camera module wrapper (`modules/exynos990/camera`)

The LineageOS Samsung camera provider (hardware/samsung `aidl/camera`) loads the module
`camera.unihal` first and falls back to `camera.<platform>`. `camera.unihal.default.so` (C, built by
`scripts/camera_build.sh`, group `camera` of `scripts/dependencies.sh`) takes that slot, opens
`camera.exynos990.so` and forwards every call, adding:

- the vendor tags declared in `/vendor/etc/hyos_camera.conf`, in new sections after the Samsung
  ones (`get_vendor_tag_ops`);
- static values per camera (`set`), or a copy of a standard Android tag under a Xiaomi name (`copy`),
  added to `get_camera_info` and to `android.request.availableCharacteristicsKeys`.

The file name matters: `hw_get_module("camera.unihal")` looks for `camera.unihal.<variant>.so` and
`camera.unihal.default.so`. The struct layout is the standard AOSP `camera_module_t`: the y2s
LineageOS device config only sets `usage_64bit` (device/samsung/universal9830-common).

What the app reads (from the decompiled app, `out/analysis/miuicamera-20261202/`, and its log):

| Need | Tag | Value |
|---|---|---|
| Lens roles (`Camera2CompatAdapterRole`, class `x6/d`) | `com.xiaomi.cameraid.role.cameraIds` (int32[]), fallback `role.cameraId` | 0 main, 1 front, 20 tele, 21 ultra wide (also known: 22 macro, 23 ultra tele, 40 aux front, 60 SAT, 61 bokeh, 80 SAT front, 81 bokeh front, 300/101 offline) |
| Output sizes (`CameraCapabilities.l0`) | `xiaomi.scaler.availableStreamConfigurations` | copy of `android.scaler.availableStreamConfigurations` (hidden key, so the app never reads it) |

Live result: the app maps 0/1/20/21 to cameras 0/1/52/2 (field of view 67.8°/68°/36.6°/104°), the
front camera and the lens buttons work (user test), and the photo stream is configured at
4032x3024.

## Capture path: the blocker

Every capture path of the app goes through the Xiaomi post-processing framework:

- MIVI2 (default on nezha, `camera.debug.mivi2` or `persist.vendor.camera.mivi.version=2`): the app
  saves a small picture (a 1440x1080 preview frame) at once and waits for the full picture from the
  HAL-side "mivifwk". On the Samsung HAL it never comes: after 40 s `notifyCaptureFailed:
  miHalBufferReceiveError`, "big picture does still not back to app", and only the small picture
  stays. This is the "bad post-processing" the user sees.
- Without MIVI2 (tested with `camera.debug.mivi2=false`): the app uses the algoup (MIVI1) path,
  which opens a session in `IMiPostProcService` through `libmicampostproc_client.so`; with no
  service the client dereferences null and the app crashes at start (`ParallelDataZip`, SIGSEGV in
  `MiPostProcSessionIntf::initialize`). It also wants `/vendor/lib64/libmialgoengine.so`.
- The device features (MIVI, parallel capture...) are compiled into the app per device family
  (`com.mi.device.*` classes, XOR-obfuscated names); nezha selects a flagship class.

On nezha the engine and the service live in the ODM (`libmialgoengine.so`, ~30 `libmialgo_*`
plugins, `vendor.xiaomi.hardware.postprocservice-V1-impl.so`, AIDL `IPostProcService/default`) and
are fed by the Qualcomm camera HAL (mivifwk-nezha); several algorithms use Qualcomm DSP/NPU.

Options under evaluation (maintainer decision):

1. Port the Xiaomi post-processing (engine, service, the plugins that run on CPU/GPU) from the nezha
   ODM and connect it to the wrapper: the app keeps its native path; Qualcomm DSP algorithms will
   not run. Large and uncertain.
2. Make the app take its plain still path (`MiCamera2ShotStill`, JPEG straight from the Samsung
   ISP): needs a change to the app (the switch is compiled per device family), so it is an app
   patch, not a HAL.
3. Ship another camera app (GCam port for the Exynos 990, LineageOS Aperture) next to or instead of
   MiuiCamera.

## Testing live without a build

Do not bind-mount over `/vendor/lib64/hw` in the global mount namespace: processes started later
(cameraserver, apps) resolve the gralloc mapper to the tmpfs and the linker refuses it
(`gralloc-mapper is missing`, cameraserver SIGABRT); a reboot clears it. KernelSU modules do not
mount on this kernel (ksud never gets post-fs-data). What works: stop `vendor.camera.provider` and
run the provider in a private mount namespace that sees the wrapper (`busybox unshare -m
--propagation private`, tmpfs copies of `/vendor/lib64/hw` and `/vendor/etc` bound inside), then
start cameraserver; the rest of the system keeps the original vendor and a reboot undoes it.

## Decision and app patch (03/12/2026)

The maintainer chose option 2. Test patch (not in the port yet; built from
`out/analysis/miuicamera-20261202/patched`, signed with the project key and bind-mounted over the
APK for the live test):

- `Te/c.e1()` (MIVI2 switch) and `Te/c.d0()` (MIVI2 or algoup) return false;
- `isParallelSessionEnable()` returns false in `Camera2Module`, `r`, `NightModule`, `ProModule`,
  `PixelModule` and `SuperMoonModule` (it only returns false by itself when MIVI2 is on, so with
  `d0()` false alone the algoup session came back and crashed).

Result: the session gets a JPEG output (format 256) from the Samsung HAL, captures go through
`MiCamera2ShotStill` (`enableParallel=false`, shot type 0) and photos are 4032x3024, ~4 MB, ISP
processed (checked on a low-light picture).

Open items from the user test:

- Zoom past 2x: with the tele (52) as role 20 the app switches lenses itself (no SAT camera) and the
  preview breaks. The tele role is commented out in `hyos_camera.conf`: zoom is digital on the main
  camera and the app caps it at 5x (`HorizontalNonSATTypeZoomSliderDrawAdapter`). The Samsung "30x
  Space Zoom" is a Samsung app feature (64 MP tele crop plus its own super resolution).
- Portrait crashes: `RuntimeException: unknown beauty type: 1` in `com.android.camera.fragment.Z`;
  `TypeElementsBeauty.initAndGetSupportItems FAIL! shineType was 1` and `ComponentUtil: INVALID
  BEAUTY! Please adapter!` at start. The beauty type is not mapped yet (candidate tag
  `com.xiaomi.camera.supportedfeatures.beautyVersion`).

## Portrait and tele: the plan (03/12/2026)

User test with the portrait fix (the "no beauty" item, type 1, is skipped in
`com.android.camera.fragment.Z.initView` instead of throwing): portrait opens (module 171, bokeh
role 61 requested) but the shutter does nothing, because no camera has role 61.

Tele with role 20: the app never opens camera 52. In NonSAT mode it zooms the main camera digitally
up to 2x (`featureRulerEndZoom = 2.0`, `LensSwitchZoomBounds = [0.6, 1.0, 2.0]`) and then looks the
tele up in a Xiaomi focal-length table ("not found target ratio by focal = 23.0", 472 times), so it
keeps trying to switch. The S20+ tele is a 64 MP sensor with almost no optical gain (5.9 vs 5.4 mm);
Samsung's 3x is a crop and 30x is its own super resolution.

The user chose to study the MIVI for portrait and to build a logical (SAT) camera for the tele.
Findings in the nezha ODM:

- Single-camera portrait needs AI segmentation, and every segmentation/matting library uses the
  Qualcomm NPU/DSP (`libanc_single_bokeh`, `libLMSceneSeg*`, `libmialgo_aio_seg`, `libqsegnet`,
  `libmiportrait_beauty_release`: `libQnnHtp`/`libSNPE`/`libcdsprpc`/`libOpenCL`). Not portable.
- Dual-camera (stereo) depth and bokeh libraries show no Qualcomm dependency:
  `libmiphone_capture_depth.so`, `libmiphone_capture_bokeh.so`, `libarcsoft_dualcam_bokeh_image.so`.
  They need synchronized frames from two cameras plus dual calibration data, and a host in place of
  the MIVI.

Both needs meet in one piece: a logical camera published by the wrapper (main + ultra wide + tele,
lens switch inside, later the frame pairs for stereo bokeh). Next steps:

1. Check which Samsung cameras open at the same time (camera 0 declares conflicts with 2 and 5;
   main + tele 52 unknown). If they cannot, the SAT camera must close one lens and open the other on
   each switch (a 300-500 ms hitch).
2. Design the virtual device in `camera_wrapper.c` (its own `camera3_device_t` ops forwarding to the
   active physical device, `android.logicalMultiCamera.physicalIds`, zoom ratio range 0.6-10, Xiaomi
   SAT role 60).
3. Only then the stereo portrait host.

### Concurrent cameras (03/12/2026, step 1 done)

`modules/exynos990/camera/tests/concurrency_test.c` loads `camera.exynos990.so` on its own, opens
two devices, configures one 1920x1080 YUV stream on each and streams preview requests on both,
counting frames (AHardwareBuffer buffers). It must run with the provider identity and linker
section, which took three tries:

- from `/data/local/tmp` the linker section is "unrestricted" and the HAL cannot load its lazy
  libraries (`libGLES_mali.so`, plugins): configure fails;
- the binary is bind-mounted over the provider path inside a private mount namespace (so the vendor
  linker section applies), runs as root, then drops to cameraserver (uid 1047, groups audio camera
  input drmrpc usb) and only then writes `u:r:hal_camera_default:s0` to
  `/proc/thread-self/attr/current` (the HAL domain cannot setuid, and root without dac_override gets
  EACCES on `/dev/video*`);
- once in the HAL domain it cannot write to the adb socket: pipe its output (`| cat`).
- Closing a device that never streamed crashes the Samsung HAL in `ExynosCamera::flush()`; the test
  exits without closing.

Result (low light, 3 a.m.): every pair opens, configures and streams at the same time with no
errors: 0+52 and 0+2 and 0+1, both cameras at the same rate (0+52: 99 frames each in 8 s). The
cameraserver resource cost (51 per camera, budget 100) is what keeps apps to one camera; a logical
camera inside the wrapper opens the physical devices directly and is not bound by it.

So the SAT camera can keep the next lens streaming in the background and switch without the
close/open hitch.

## Logical camera attempt and pause (03/12/2026)

`modules/exynos990/camera/logical_camera.{c,h}` publishes a logical camera (config
`logical 6 0 2 52`, role 60; the provider enumerates 0..n-1, so the wrapper reports 7 cameras).
Live: the app adopted it as SAT (`role 60 <-> 6 = [0, 2, 52]`), zoom switched lenses at ~2.03x, but:

- waiting for the previous lens to drain stalls (the Samsung HAL holds its last frames until new
  requests come), so a switch flushes it first (~6 dropped frames);
- two configured lenses with full-size JPEG streams exhaust the camera ION memory (tele FLITE
  buffer allocation failures), so the old lens is closed on a switch; each switch then freezes the
  preview for about 1 s (open ~0.3 s, configure ~0.13 s, first frame ~0.5 s);
- the app zooms out to 0.6x with a crop region wider than the array, not with zoomRatio (fixed in
  `logical_zoom`, not tested before the pause).

Key finding for a resumption: the Samsung HAL has hidden logical cameras of its own that the
provider never enumerates (probe of `get_camera_info` 0..127 from the provider identity):

| id | cost | physical | focal |
|---|---|---|---|
| 20 | 100 | 0, 52, 2 | 5.40 |
| 21 | 100 | 52, 0 | 5.90 |
| 23 | 100 | 0, 2 | 5.40 |
| 50 | 51 | — | 5.90 |
| 80 | 51 | — | 2.58 |

Camera 20 (main + tele + ultra wide) is very likely the Samsung app's seamless zoom device; the
wrapper could publish it (instead of its own logical camera) with role 60 and let the Samsung HAL
switch lenses internally.

The maintainer paused the camera adaptation here (03/12/2026). Nothing is in the port: the wrapper,
the logical camera, the app patch (`out/analysis/miuicamera-20261202/patched`) and the tests stay in
the tree and `out/` for a later resumption. The device was put back on the original provider; the
patched APK bind mount disappears on the next reboot.

## Tele resumption: the Samsung seamless zoom camera (04/12/2026)

The maintainer resumed the tele work. Instead of the wrapper's own logical camera (lens switch by
close/open, ~1 s freeze), the plan is to publish the Samsung HAL's hidden logical camera 20
(main + tele + ultra wide) to the app as the SAT camera and let the HAL switch lenses.

What `libexynoscamera3.so` (LineageOS y2s vendor) shows, from its strings:

- a full dual/triple pipeline: `ExynosCameraFrameFactoryPreviewDual`, master/slave cameras, a
  "dual standby" thread that keeps the next lens ready, `ExynosCameraFusionWrapper` and
  `fakefusion` plugins for the switch, dual calibration data (from EFS or sysfs);
- the switch is driven by the zoom ratio: "Change dual mode ... masterCamId (%d -> %d) slaveCamId
  ... zoomRatio = %f" and "CaptureIntent(%d) / SAMSUNG_ANDROID_SCALER_ZOOM_RATIO(%f/%f)", plus a
  fallback to the main lens by light and object distance ("change fallback state ... lux(%d),
  objectDistance(%d)");
- the control tags are Samsung vendor tags: section `samsung.android.scaler` (`zoomRatio`,
  `zoomMapRatio`, `zoomJumpTargetRatio`, `zoomLockState`...), `samsung.android.logicalMultiCamera`,
  `samsung.android.control` (`cameraClient`, `cameraClientHint`); the HAL also fills
  `android.logicalMultiCamera.physicalIds`.

So the wrapper would publish camera 20 under its own id with role 60, translate the app's zoom
(`android.control.zoomRatio` and the crop region, which the app uses below 1x) into
`samsung.android.scaler.zoomRatio`, and report the active lens back. Before writing it, the
behaviour of camera 20 has to be measured on the device.

### Probe: `modules/exynos990/camera/tests/zoom_probe.c`

`zoom_probe [module] ID [W H [RATIO...]]` prints the whole static metadata of a camera (vendor tags
by name), opens it, streams one YUV output and sweeps the zoom (default 1 0.5 1 2 3 4 10 1, 2 s
each) through `samsung.android.scaler.zoomRatio` (and `android.control.zoomRatio` when listed). For
each step it prints the frames, the longest gap between frames (the switch hitch), the active
physical camera and the Samsung zoom/lens result tags when they change. It also prints the Samsung
entries of the default preview settings (for example `cameraClient`).

Built on 04/12/2026 with the wrapper's NDK and flags (`out/camera/tests/zoom_probe`; not run yet,
the phone was away). Run it like `concurrency_test` (same identity and mount namespace steps,
"Testing live without a build" above and "Concurrent cameras"):
`zoom_probe 20 1920 1080 | cat`, then the same for 21 and 23.

Questions it answers: does camera 20 open and stream through the HAL3 module at all (it is not in
the provider list); which tag switches the lens; how long a switch takes; does it need
`cameraClient` set; what zoom ratio range and physical ids it reports.

First runs (06/12/2026, after the 60 fps work; not finished). The probe had been linked against
`libandroid.so`, which the vendor linker section does not offer ("CANNOT LINK EXECUTABLE"); it only
needs `AHardwareBuffer_*`, so it is now linked against `libnativewindow.so` (with the include
directories of `scripts/camera_build.sh`) and run like `concurrency_test`
(`/data/local/tmp/zoom_run.sh`: a private mount namespace, bound over the old provider path).
Camera 20 opens (`HAL3_camera_device_open`: master 0, slave 2) and its static metadata lists
`samsung.android.scaler.availableMinDigitalZoom` 0.5, `availableMaxDigitalZoom` 30 (per-camera
list 30 12 1 6 10 10 10 1 10 10), `zoomMapRatio` 5 and `logicalMultiCamera.masterPhysicalId` "0";
zoom is controlled by `samsung.android.scaler.zoomRatio` (no `android.control.zoomRatio`).
`configure_streams` fails with -22 on cameras 20, 23 and also 0:
`m_enumStreamInfo: Invalid stream rotation N`, a different N (86 to 101) every run, although the
probe zeroes the stream (now `memset`) and the same one-stream setup worked in `concurrency_test`
on 03/12. Building against the AOSP `camera3.h` (32-bit `usage`) instead of the Samsung one did not
change it. Next: compare with the adapter's working configuration (legacy data space, usage
flags, the format) to find the field the HAL reads.

## MediaTek reference: the MIVI framework is SoC-neutral (04/12/2026)

To see how the HyperOS camera post-processing is built outside Qualcomm, the MediaTek HyperOS 4
ROM of `rodin` (OS4.0.4.0.XOJCNXM, China, Dimensity, Android 17) was extracted to
`out/extract/hyperos/rodin/` and compared with nezha. Only reading and `readelf`/`nm`/`strings`;
nothing was copied into the port.

### Layers

| Layer | rodin (MTK) | nezha (Qualcomm) | Platform dependency |
| --- | --- | --- | --- |
| Camera provider for the framework | `libmicamera_aidl_provider/device` (hosted in `camerahalserver`) | same libraries | none |
| MIVI HAL core (modes, ZSL, snapshot control, DSAC, policy) | `libmicamera_hal_core`, `libmicamera_hal_policy` | same | none on rodin (nezha's core links the Qualcomm `libmetatagwrapper`) |
| Platform adapter | `libmicamera_adapter` (`mivifwk/hal/adapter/mtk`, wraps mtkcam) | `libmicamera_adapter` (`mivifwk-adapter-nezha`, `dlopen`s `/odm/lib64/hw/camera.qcom.so` as a HAL3 `camera_module_t`) | **all of it** |
| Algorithm engine | `libmialgoengine` (+ `_custom`, which uses `libmtkcam_imgbuf_v2`) | same engine | engine: none |
| Plugins | `odm/lib64/camera/plugins/{capture,streaming,common}` (49) | `odm/lib64/camera/plugins` (44) | per plugin, see below |
| App side | `libcamera_algoup_jni` loads `/vendor/lib64/libmialgoengine.so` in the app process (sphal); `libcamera_ispinterface_jni` talks to the MTK `isphal` | same `algoup`/`mianode`, no `isphal` | `ispinterface` only |

The core and the adapter meet at **one exported symbol**: `libmicamera_hal_core` imports only
`getAdapterProviderInstance()` from `libmicamera_adapter`, on both ROMs. Everything else goes
through virtual interfaces, implemented by both adapters:
`micam::IMicamProvider`, `IMicamDevice`, `IMicamDeviceSession`, `IImageBuffer`,
`adapter::AdapterManager`, `MetaImplBase` (metadata), `PrivInfoHolder`/`PrivInfoUtil` (lux index,
SAT input, smooth zoom, camera role ↔ id), `FeatureSettingDec` (capture/streaming feature
decisions), `CustomizationIntf` and `PlatformInfoHolder`. Apart from the adapter, the transitive
closure of the rodin provider, policy and engine has no MediaTek library (81 Xiaomi libraries from
vendor/odm plus AOSP/LLNDK ones).

### Plugins

- **Portable as binaries** (CPU, GLES/Vulkan or OpenCL): the ArcSoft RAW plugins `arcrawhdr`,
  `rawsuperlight_turbofusion(_front)` (super night), `arcsoftsr`, `sranchor`, `rawhdranchor`, plus
  `misat` (`libmiSAT`, OpenCL), `ldc`, `filter`, `watermark(V2)`, `skinbeautifier`,
  `beautydeformation`, `swjpegencode`, `swflip`, `gainmap*`, `jpegrAggr`, `depurple`. They list
  `libmtkcam_metadata.so` in NEEDED but import no symbol from it; they read `xiaomi.*` tags
  (`xiaomi.ae.*`, `xiaomi.hdr.*`, `xiaomi.sensorinfo.*`, `xiaomi.multiframe.inputNum`...), which the
  adapter fills. The ArcSoft libraries (`libarcsoft_hdr_raw`, `libarcsoft_turbo_fusion_raw_super_night`,
  `libarcsoft_raw_sr`) need only `libmpbase`, `libarc.ion` (dmabufheap) and `libOpenCL`, and carry
  OpenCL tuning for **Mali-G77**, the Exynos 990 GPU; the LineageOS y2s vendor has `libOpenCL.so`.
- **Not portable** (MediaTek APU through `libneuron_runtime`, or the whole mtkcam stack): `capdepth`,
  `miaiie`, `portraitrepair`, `asdasync`, `asdmeta`, `midualbokehstream`, `GestureEffects`, and the
  `hwproc`/`hwjpeg`/`hwstream`/`hwhalproc` plugins (MTK ISP reprocessing and JPEG).

### Lens and zoom configuration

- `odm/etc/camera/miSAT_params_2sat*.json` and `miSATTRatio_params_2sat*.json`: plain JSON with
  the SAT geometry per lens pair (master/slave sensor size, effective focal length, pixel size,
  baseline `paramTX` in mm, fallback/optical ratios, launch ratios `paramUW/W/T`). Can be filled
  with the S20+ values.
- `CameraPlatformInfo.bin` and `CameraImageSize.bin`: JSON lightly obfuscated with a
  position-dependent XOR (sensor ↔ role map, EEPROM/calibration offsets, sizes per mode). Device
  specific; would be written for the S20+, not reused.

### What this means for the Exynos 990

The MIVI path that would give the HyperOS camera app its own processing (and real SAT, night, RAW
HDR) is:

1. take the rodin MIVI framework (provider, core, policy, engine, utility libraries) unchanged;
2. write **our own `libmicamera_adapter`** that implements the interfaces above on top of the
   Samsung HAL3 module, the way the Qualcomm adapter wraps `camera.qcom.so`; the two existing
   adapters give two independent references for each vtable;
3. ship only the portable plugins, and translate the Samsung results (RAW bursts, AE/AWB, lux,
   zoom/active physical camera) into the `xiaomi.*` tags the plugins read;
4. fill the SAT JSON and the platform info for the S20+ lenses.

Risks: reverse-engineering about ten C++ interfaces (ABI must match exactly); the ArcSoft image
quality depends on per-sensor tuning that does not exist for the S20+ sensors; and the Samsung HAL
must deliver RAW bursts with the metadata the RAW plugins expect. This is a large project and was
not started; the tele work through the Samsung seamless zoom camera (previous section) stays the
next step. The rodin extraction (14 GB) and download (9.7 GB) are kept in `out/` while this is
being evaluated.
