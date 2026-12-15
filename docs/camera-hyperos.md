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

Through the MIVI adapter instead (08/12/2026): `camera 20 60` was added to the kit's
`hyos_micam.conf`, and the adapter's session probe was run on it (`hyos_micam_probe --camera 20`,
in a private namespace over the kit). Logs are in `out/logs/sat-20261208/` and
`out/micam-adapter/y2slte/test-logs/20261208T183505Z`.

- The "Invalid stream rotation" error is gone: the adapter's `camera3_stream_t` setup is
  accepted. The adapter hands camera 20 over (role 60, cost 100, master 0, slave 2).
- A CPU YUV stream becomes `PREVIEW_CB`, and `configure_streams` then fails in
  `setDualSolutionRefSize` (`outputPortId -1`). The probe's new `--preview 1` option uses an
  app-like preview stream (IMPLEMENTATION_DEFINED, GPU and composer usage). With it,
  configuration passes (1920x1080, usage 0x20933).
- The first request then fails (-19, the HAL state goes to ERROR):
  `processCaptureRequest_vendor_initDualSolutionZoom` → `ExynosCameraFusionWrapper::m_initDualSolution`:
  `[Fusion] m_previewHandle is NULL`.
- **Cause:** the seamless zoom needs Samsung's triple fusion plugins. The HAL loads them through
  `libuniplugin.so` as `libtriplepreview_interface.so` (`TriplePreviewPlugin`) and
  `libtriplecapture_interface.so` (`TripleCapturePlugin`), and at start-up it logs
  `[FUSION] PREVIEW/CAPTURE load failed`. The LineageOS 24.0 y2s vendor does not ship them; it
  has only `libexynoscamera_fakefusion[_plugin].so`. That is an `ExynosCameraPlugIn`
  (`CREATE_PLUGIN`), not a UniPlugin (`uni_plugin_load/init/set/get/process`), so it cannot
  stand in for them.
- **Ways forward** (the owner chose 2 on 08/12/2026, next section):
  1. Take the triple plugins (and their libraries) from the Samsung SM-G986B stock vendor. That
     needs a Samsung blob recipe in `blobs/`, since the Samsung firmware is no longer in `out/`.
  2. Write our own pass-through `libtriplepreview/capture_interface.so` on the UniPlugin API. It
     would show the master lens frame with no smooth transition; the plugin's keys have to be
     reverse-engineered.
  3. Digital zoom on the main camera only, with a higher maximum: low quality past 8x.

### Our own fusion pass-through (08/12/2026)

The owner chose option 2. `modules/exynos990/camera/fusion/fusion_plugin.cpp` builds both
`libtriplepreview_interface.so` and `libtriplecapture_interface.so` (one source, `FUSION_NAME`
per library; no Samsung binary). Until 14/12/2026 it was built by hand with the NDK into
`out/camera-fusion/y2slte/` and pushed into the test kit's `/vendor/lib64` only, so images with
camera 20 shipped without it and the rear camera failed every request. Since 14/12/2026
`scripts/micam_adapter_build.sh` builds both libraries with the adapter and `scripts/micam_stack.sh`
installs them in `vendor/lib64` (port module and kit). Tested on the device through the adapter's session probe
(`hyos_micam_probe --camera 20 --preview 1`, kit only); logs in `out/logs/sat-20261208/`.

How the HAL drives it (reverse engineered from `libuniplugin.so` and `libexynoscamera3.so`):

- **Loading.** `libuniplugin` has a table of 41 plugins (name, library, `create_plugin_handle`).
  It `dlopen`s the library, calls `create_plugin_handle()` without arguments and uses the object
  only through its vtable: dtor, deleting dtor, `init()`, `deinit()`, `process()`,
  `set(int, void*)`, `get(int, void*)`; 0 is success.
- **Starting the loader.** The HAL loads the fusion plugins in `m_uniPluginThreadFunc`, and that
  thread is started only by `setParameters_vendor`. This is the Samsung `set_parameters`
  extension, `camera3_device_ops.reserved[0]`, which the Samsung app calls. The adapter now calls
  it after every stream configuration with the text of a new `params <id> <key=value;...>` line in
  `hyos_micam.conf`. The kit uses `params 20 shootingmode=0`. Without it, the first request fails
  with `m_previewHandle is NULL`.
- **Frames.** `set 0` hands a source frame and the output buffer in one 168-byte structure. It
  carries the UNI camera type at +0 (32 wide, 33 tele, 36 ultra wide), the Y/UV pointers, the
  fds, the formats and the sizes. Single mode makes one call per frame. Dual mode makes two, the
  master and then the slave, both with index 0. `process()` must then write the output.
- **Crop.** `set 25` carries the request crop region in wide active array coordinates
  ({x1, y1, x2, y2}). The HAL reads `get 81` (`m_getActiveZoomInfo`) back as four rects at +152,
  +168, +184 and +200, and makes them the per-lens crop and 3A statistics regions; it also hands
  them back in `set 81`. A zeroed `get 81` gave empty regions and a dark AE. The plugin answers
  the request crop.
- **Displayed camera.** `get 87` (`UniPluginDualCameraParam`, 60 bytes) is read by
  `setFusionParam`. A zero `dispType` aborts the HAL with "invalid uniCamType(0)". Echoing the
  camera of `set 87` (+44) made the HAL switch lenses in a loop. That value is
  `getDualSelectedCam()`, or a fixed 33 on some dual frames, not the camera to show. The plugin
  reports the camera it actually shows.
- **Lens choice** is the HAL's own (`m_opmodeByZoomRatio`). It uses the Samsung
  `samsung.android.scaler.zoomRatio`, range 0.5 to 30, 1.0 = wide:

  | Samsung zoom | Mode | Lenses |
  | --- | --- | --- |
  | under 1 | dual | ultra wide master, wide slave |
  | 1 to 1.5 | dual for 300 frames after a zoom change, then single | wide (+ ultra wide) |
  | 1.5 to 2 | dual | wide master, tele slave |
  | 2 to 10 | dual | tele master, wide slave |
  | 10 and up | single | tele |

  The ISP crop follows `android.scaler.cropRegion`, capped at `availableMaxDigitalZoom` 8. The
  Samsung ratio does not reach the plugin, so zoom past 8x needs a crop in the plugin fed by the
  requested ratio (done, "Past 8x" below).
- **Frame rate.** In dual mode `PIPE_SYNC` (pipe 41, syncType 3) pairs the two sensors. When AE
  lets one sensor drop to 25 fps, about 1 frame in 6 goes out as "Skipped frame. Force callback
  result" (a buffer error). With `android.control.aeTargetFpsRange` [30, 30] there were none. The
  adapter will have to fix the range for camera 20.
- **Darkness** in the first runs was the room, not the pipeline: the tele alone (camera 52, no
  fusion) gave the same mean luma, and both were normal with the light on.

Result: the pass-through shows the master lens (no smooth transition) and passes at 30 fps with
no buffer errors at Samsung zoom 0.6 (ultra wide), 1, 1.6, 2.5, 5, 10 and 20 (crop region at
the same ratio, capped at 8). The 10x and 20x frames are the cropped tele and look the same,
since the crop stops at 8x. The probe gained `--zoom` (Samsung ratio, `android.control.zoomRatio`
and a centered crop region), `--crop` (crop ratio apart from `--zoom`) and `--fps` (fixed AE
range), and it prints the exposure and the zoom characteristics.

**Past 8x (08/12/2026).** The adapter publishes the Samsung ratio of the last request
(`samsung.android.scaler.zoomRatio`, 0x80040015) as `float hyos_micam_fusion_zoom()`, exported
by `libmicamera_adapter.so` and only set when the camera has `params` (camera 20). The plugin,
in the same process, looks it up once (`dlsym(RTLD_DEFAULT)`, else `dlopen` with `RTLD_NOLOAD`)
and, when the requested ratio is above the ISP ratio (wide width / set 25 crop width), crops the
centered rest of the master frame and scales it back with libyuv `ScalePlane` + `UVScale`
(bilinear, from the vendor `libyuv.so`; a plain C bilinear fallback). Tested on the device with
the probe: zoom 15 → plugin 1.88x and zoom 30 → plugin 3.75x over the ISP 8x, 330 frames each at
30 fps without errors, 11-16 ms per 1080p frame (the plain C version took 15-25 ms; the cost is
mostly reading the uncached DMA-BUF). `get 87` still reports the ISP ratio.

**Camera 20 in the HyperOS camera app (11-12/12/2026, kit only).** Camera 20 is framework camera
0 in `hyos_micam.conf` (`camera 20 0 0`, `params 20 shootingmode=0`, `fusion 20 8 30`); the
adapter turns the app zoom into the Samsung ratio and caps the crop region at 8x, and marks each
buffer of the request with the zoom left past 8x (by DMA-BUF inode), which the MIVI service scaler
crops from the centre (`hyos_micam_fusion_crop`). The app test of 12/12 found three faults:

- the preview jumped while zooming: the plugin's crop divided the last request's ratio by this
  frame's ISP ratio, a few frames older, and wobbled between 0.88x and 1.12x below 8x;
- past 8x it looked like ~30x: the plugin and the scaler both cropped the same frame (13.8x gave
  8 × 1.73 × 1.73 ≈ 24x). The plugin no longer crops at all (pass-through copy only); the scaler's
  per-request crop is the only one. A kit-only switch (`/data/local/tmp/hyos-micam/fusion.nocrop`,
  read once a second by `hyos_micam_fusion_crop`) confirmed the Samsung HAL stops at 8x on its own:
  with it at 16x the preview fell back to ~8x;
- the app closed: the scaler looks a buffer's size up in `/proc/self/maps`, which is not read
  atomically, and a lookup that found nothing (0 bytes) fell back to the announced layout (stride
  1472 for the app's 1440x1080 buffer) and libyuv `UVScale` wrote past its end (SIGSEGV). It now
  reads the maps again, then takes the DMA-BUF's own size, and keeps nothing it could not map.

After the three fixes the owner zoomed 1x to 16x and back: the scale matches the number on screen
and there are no jumps (12/12/2026). A lens switch (wide ↔ tele, also the HAL's fallback to the
wide at ~8x in some scenes) can still shift the framing, since the pass-through does not align the
lenses (`shift(0,0)`). One run before the fixes ended in a whole-SoC freeze (Samsung reset reason
`WPON`, hardware watchdog, no panic) at ~2.9x during a wide → tele switch; cause not found, not
seen again (logs in `out/micam-adapter/y2slte/test-logs/panic-20261213T005814Z/`).

Pending:

- the capture plugin path (photos: `set 104/105`, `get 85/92/12`);
- camera 20 for MIVI: role 60, translate `android.control.zoomRatio` into the Samsung ratio and
  the crop region, fix the AE fps range, `activePhysicalId`, `params 20` in the repo
  `hyos_micam.conf`;
- the build script and the port module install of the two plugins.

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

- **Portable as binaries** (CPU, GLES/Vulkan or OpenCL): `misat` (`libmiSAT`, OpenCL), `ldc`,
  `filter`, `watermark(V2)`, `skinbeautifier`, `beautydeformation`, `swjpegencode`, `swflip`,
  `gainmap*`, `jpegrAggr`, `depurple`. They list `libmtkcam_metadata.so` in NEEDED but import no
  symbol from it; they read `xiaomi.*` tags (`xiaomi.ae.*`, `xiaomi.hdr.*`, `xiaomi.sensorinfo.*`,
  `xiaomi.multiframe.inputNum`...), which the adapter fills. Filter, watermark and swjpeg run here.
- **Correction (09/12/2026): the ArcSoft RAW plugins are not portable.** The 04/12 analysis put
  `arcrawhdr`, `rawsuperlight_turbofusion(_front)`, `arcsoftsr`, `sranchor` and `rawhdranchor` in
  the list above because their libraries only link `libmpbase`, `libarc.ion` and `libOpenCL` and
  name the Mali-G77. That was wrong. Their GPU code is precompiled Mali binaries for a newer
  driver (MBS2 v44), `libarc.ion` allocates on the MediaTek `mtk_mm` heap, and their neural
  networks are MediaTek NPU (MDLA 5.3) programs embedded in the library itself, loaded with
  `mcSuperNetMTK_NPUCreateFromArray` (no `libneuron_runtime` in NEEDED, which is why the scan
  missed them). Embedded DLA blocks: `libarcsoft_turbo_fusion_raw_super_night` 23,
  `libarcsoft_raw_sr` 23, `libarcsoft_hdr_raw` 17, `libarcsoft_portrait_hdr_raw` 16,
  `libarcsoft_turbo_fusion_raw_portrait_super_night` 4, `libarcsoft_scbokeh_video` 4. No
  `.tflite` source is shipped, so they cannot be rebuilt for the Exynos NPU. The super night was
  run on the device and fails on these models (`docs/micam-raw-plugins.md`).
- **Not portable** (MediaTek APU through `libneuron_runtime` or embedded MDLA models, or the whole
  mtkcam stack): the ArcSoft RAW plugins above, `capdepth`, `miaiie`, `portraitrepair`,
  `asdasync`, `asdmeta`, `midualbokehstream`, `GestureEffects`, the bokeh libraries
  (`libmibokeh_mt6873`, `libanc_single_*bokeh`), `libmialgo_ie_capture`/`sd`/`ai_vision`/`ds_nn`,
  and the `hwproc`/`hwjpeg`/`hwstream`/`hwhalproc` plugins (MTK ISP reprocessing and JPEG).
- **Where rodin keeps its models:** embedded in the ArcSoft libraries (above); loose MDLA files
  in `vendor/etc/camera/*.dla` (autofocus detection and tracking), `vendor/data/model/*.dla`
  (MEMC, text, object detection, `x2/x3_SR_dynamic`), `vendor/etc/nn/{cam_aimemc,video_aimemc,
  video_aisr,ot}` (frame interpolation, video SR); other formats in `odm/etc/camera`
  (`sg_*_model`, `aivsModel_*`, `*.minn` stereo depth, `facesr_*_apu*.model`, `ldc/ldc_cap_model`,
  `ai_scene.bin`), most of them APU builds as well.
- **Replacement path (09/12/2026):** open models per plugin (portrait/bokeh: MediaPipe selfie
  segmenter + Depth Anything V2 Small; scene: Places365/MobileNet; gesture: MediaPipe; HDR,
  night, multi-frame SR and enhancement: classic GPU algorithms; RAW denoise: PMRID; SR:
  Real-ESRGAN compact), the quantized CNNs on the Exynos NPU through the vendor's EDEN runtime,
  the rest on the Mali GPU. NPU access and probe: `docs/npu-eden.md`.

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
