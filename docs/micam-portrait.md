# Rear portrait (bokeh) for the MIVI camera

The HyperOS camera app's rear portrait mode runs rodin's dual-camera bokeh graphs. None of
their portrait nodes port to the Exynos 990 (MediaTek APU or MDLA models, `docs/camera-hyperos.md`,
Plugins), so HyOS990 writes its own. Started 10/12/2026.

## What rodin does

- The app opens a bokeh logical camera (Xiaomi role 61) with a master (main) and a slave
  (auxiliary) physical camera (`docs/micam-adapter.md`, start-up).
- Preview (`dualbokehpreview.json`): `SourceBuffer -> VSEMCNR (hwhalproc) -> AsdAsync ->
  DUALBOKEH (com.xiaomi.plugin.midualbokehstream) -> faceBeauty -> ...`: live blur.
- Photo (`dualbokehsnapshot.json`): the master burst goes through RAW HDR / super night, Raw2Yuv
  and MFNR, the slave RAW (`SourceBuffer1` port 1) through `Raw2YuvSelection*`;
  `CapdepthInstance` (`com.xiaomi.plugin.capdepth`) takes the master YUV (port 0) and the
  selections (ports 1–3) and gives a depth map to `CapbokehInstance` (`com.xiaomi.plugin.capbokeh`,
  port 1), which also takes the retouched master (port 0) and renders the photo, then
  beauty deformation, filter, watermark and JPEG.

## ArcSoft and Xiaomi imaging libraries: nezha against rodin (10/12/2026)

Inventory of both HyperOS ROMs and the LineageOS y2s vendor (`/mnt/wsl/hyos-out/analysis/arcsoft-compare/`:
`nezha.txt`, `rodin.txt`, `y2s.txt`, `deps.txt`, `nezha-bokeh.txt`). The y2s vendor has no ArcSoft or
Xiaomi algorithm at all: the Exynos HAL and its plugins (`libexynoscamera*`, `libvpl`), the EDEN NPU
runtime and Samsung's dual-camera calibrations (`vendor/firmware/dual_cal_wide_swide.bin`,
`dual_cal_wide_tele.bin`).

| Library | nezha (Snapdragon) | rodin (Dimensity) |
|---|---|---|
| `libmiphone_capture_depth.so` (stereo depth) | 10.1 MB, needs only libc/libm/libdl/liblog/libc++_shared; CPU | 1.5 MB, OpenCL with precompiled binaries, `libmiphone_dualcam_depth_aideploy` (APU), `libmiaio_aio_seg` |
| `libmiphone_capture_bokeh.so` (render) | 15.6 MB, same: CPU only | 3.6 MB, OpenCL with precompiled binaries |
| `libmiphone_dualcam_depth_aideploy.so` | QNN/DSP | APU |
| `libanc_single_bokeh.so` (single-camera) | GLES + Adreno CL binaries + NN | same |
| `libmialgo_aio_seg.so` (segmentation) | `libcdsprpc` (Hexagon DSP) + OpenCL binaries | OpenCL binaries |
| `libarcsoft_scbokeh_video.so` (video bokeh) | `libarcsoft_qnnhtp` (Qualcomm HTP) | APU models |
| `libarcsoft_raw_sr`, `..._portrait_super_night`, RAW HDR | `libarcsoft_qnnhtp` + `libcdsprpc` | embedded MDLA models |
| `libhandgesture.arcsoft.so` | identical file in both (needs only `libmpbase`) | identical |
| `libmorpho_Depurple.so` (purple fringe) | no dependencies (CPU) | no dependencies (CPU) |

The nezha `libmiphone_capture_depth.so`/`libmiphone_capture_bokeh.so` import only libc and the C++
runtime; the two Hexagon symbols they reference (`HAP_debug_runtime`, `HAP_debug_v2`) are WEAK, so
they load without the Qualcomm DSP. Their strings are obfuscated and they call `dlopen`, so what
they load at run time (if anything) has to be seen on the device. API (C): `MialgoCaptureDepth*`
(`PreLaunch`, `Launch`, `AddFrame`, `Process`, `Destory`...), `MialgoCaptureDepthRefine*`,
`MialgoBokehDepth*`, `MialgoCaptureBokeh*` (`ParseDepth`, `Process`...). They are the candidate
for a stereo portrait (main + ultra wide) if they take a calibration we can build from Samsung's
`dual_cal_wide_swide.bin`; the nezha `capdepth` plugin around them also needs
`libaispalgoprocessor.so` → `libmialgo_aisp.so` (not checked yet). The rodin builds do not port.

### nezha camera plugins on the S20+ (10/12/2026)

Owner decision (10/12/2026): nezha is the port's main base, so its camera libraries and plugins
are preferred; what runs on the Exynos 990 is reused, what does not is recreated modelled on
nezha's. The 88 nezha MIVI plugins were sorted by their dependency closure
(`/mnt/wsl/hyos-out/analysis/arcsoft-compare/nezha-plugins-class.txt`; `libdmabufheap` is
generic AOSP and not counted):

- **CPU only (31):** `capbokeh`, `capdepth`, `capdepthrefine`, `mialgoallinone`,
  `midualcamallinone`, `deflicker2`, `depurple`, `dsac`, `edof`, `filmnoise`, `filter`,
  `gainmap`, `gainmapPostProc`, `heifedit`, `jpegrAggr`, `losslessjpeg`, `memcpyCustomization`,
  `mialgoanchor`, `mialgooptics`, `mileicafilter`, `movieeffect`, `pack2unpack`, `psmetasplit`,
  `quality`, `remosaic`, `supermoon`, `swflip`, `swjpegencode`, `videofilter`, `watermarkV2`,
  `memcpy` (some use EGL/GLES, present on the Mali).
- **To check (15):** GPU code with Adreno binaries or Qualcomm NN strings (beauty, face align,
  single-camera bokeh preview, `frontbokeh`, `portraitrepair`, `ldc`/`previewldc`, gestures,
  `watermark`, `gpu`, `ecdsnapshotdet`, `yuvresize`, `arcsoftPT`): they may fall back to the CPU
  or compile OpenCL source at run time, or not.
- **Qualcomm (42):** CamX/CHI (`offcam*`, `offline*`, `misv2/3`, `mitie`, `asd`...),
  Hexagon/QNN (`arcsoftAP`, `arcsoftSSSH`, `arcsoftvideobokeh`, `intelligentfocus`, `anchor`,
  `legendST`), SNPE (`sdsr`); `pixman`/`yuv2Heic` miss `libandroidicu`.

The MIVI core running on the phone is rodin's (MediaTek build). The nezha `capbokeh`, `capdepth`,
`capdepthrefine` and `depurple` plugins need, besides the libraries rodin also has:
nezha's `libcom.xiaomi.cam.miexifmgr.so`, `libmetatagwrapper.so` (`libaispalgoprocessor.so`,
`libcameraopt_stub.so` for some), nezha's `libmiphone_capture_depth.so` (rodin's has another
API), and 5–8 symbols that rodin's `libcom.xiaomi.pluginutils.so`/`libcom.xiaomi.debug.so` lack
(`PluginUtils::dumpToFile`, `PluginUtils::generateJsonFileOfDump`, `PluginPerfLockManager`
constructor/destructor, `midebug::gMiCamOfflineLogGroup/Level`), 16 in all with the DFX ones:
see "Bridge" below. Both builds export the same plugin entry (`Name`, `miviconnect`); whether the structures
they share with the core (`MiImageBuffer`, `ProcessRequestInfo`, metadata tags) have the same
layout in the Qualcomm and MediaTek builds is the device test.

### Bridge: the nezha symbols rodin lacks (10/12/2026)

The full check (every library those plugins load, resolved against the rodin blobs, the LineageOS
vendor and the nezha system) left 16 strong symbols undefined, all logging, dumps, Qualcomm perf
locks and Xiaomi fault reports (DFX): `PluginUtils::dumpToFile(const char*, MiImageBuffer*,
std::string*)`, `generateJsonFileOfDump`, `printAndroidAndOfflineLog`, `PluginPerfLockManager`
constructor and destructor, `midebug::gMiCamOfflineLogGroup`/`Level` (4-byte objects),
`midebug::Log::catchLogEncryptLog`, `DFXEvent` (constructor, destructor, `setErrorPicture`,
`setSkynetMessage`, `putString`) and `CameraDFX` (`GetExifInfo`, both `ReportToDFX`). Rodin's
copies have older forms (`dumpToFile` without the string, `MiaPerfLock`, another camdfx API).

`modules/exynos990/micam_adapter/service/nezha_compat.cpp` defines them in the service executable
under their exact mangled names and `configs/micam-adapter/CMakeLists.txt` exports them
(`NEZHA_COMPAT_SYMBOLS`), the same way as `SetTaskProfiles`: the executable is in the linker's
global group, so the plugins bind to it. They are no-ops (the two log calls go to logcat).
`GetExifInfo` returns a `std::string` through x8 (nezha's stores three zero words there first); the
bridge returns a 24-byte zero struct, also through x8, which is libc++'s empty short string
(checked in the disassembly). Built and checked offline: all 16 exported. Not tested on the
device; whether the structures the nezha plugins share with rodin's core (`MiImageBuffer`,
`ProcessRequestInfo`, metadata) have the same layout is still the device test.

### Dual-camera calibration (10/12/2026)

How nezha gets it: `capdepth` (`MiDualCamDepthEXPlugin::InitDepth`) opens
`/odm/lib64/libmicamera_adapter.so`, calls its `GetInstance()` (an `AdapterManagerImpl`: slot 2
`Init`, slot 4 `GetHolderInstance` returning a `shared_ptr` to the info holder) and then the
holder's `findDualCamCaliData(int mainSensorType, int auxSensorType)` (vtable offset 904), which
returns a `std::vector<uint8_t>` (at most 10000 bytes, copied into `calib_buffer`); empty means
"get cali data fail". So the calibration comes from the **platform adapter, that is, ours**:
our adapter must export `GetInstance` with that object layout (on top of rodin's
`getAdapterProviderInstance`).

nezha's Qualcomm adapter (`QcomPrivInfoUtil::fillDualCamCaliData`) reads the files
`com.xiaomi.dcal.<pair>.data` (per unit, `/data/vendor/camera`) or `.golden` (factory default,
`/odm/etc/camera`), with pair names `w_<id>.u_<id>`, `w_<id>.t_<id>`, `w_<id>.t4_<id>`,
`t_<id>.t4_<id>`, the ids from `persist.vendor.camera.rear{Main,Ultra,Tele,Tele4x}.vendorID`.
nezha ships eight `.golden` files, rodin three (4096 bytes each).

The files are XORed with a 256-byte repeating key. Blocks 4–14 of every nezha golden file are
zero in clear, so the key is simply bytes 0x400–0x4ff of any of them: nothing to store in the
repository. Decoded layout (little-endian, packed, odd offsets):

| Offset | Field |
|---|---|
| 0x000 | `"Xiaomi"` |
| 0x020 | version string (`01.00.44P1_G`) |
| 0x04d, 0x071 | date (`25.06.18`) and calibration time strings |
| 0x0a1, 0x0c1 | module ids, main then aux (`"03, 9B, B1"`) |
| 0x0e1 | uint16 main width, height; aux width, height; calibration width, height (4096x3072, 4096x3072, 2000x1500) |
| 0x0ed | main intrinsics, 5 doubles: fx, cx, fy, cy, 0 |
| 0x115 | aux intrinsics, same 5 |
| 0x13d, 0x17d | main and aux distortion, 8 doubles each (OpenCV order) |
| 0x1bd, 0x1ed | rectified projections P1, P2: f, cx, f, cy, Tx, Ty (P2 holds f × baseline: −24776 = 1376 × 18.0 mm for the vertical wide/ultra-wide pair, Tx for the horizontal wide/tele pairs) |
| 0x21d, 0x265 | rectification rotations R1, R2 (3x3) |
| 0x2ad | R (aux to main) and, at 0x2f5, T in mm |
| 0x30d–0x398 | further doubles and floats, not identified yet |
| 0xfff | one byte, not a plain sum, XOR or common CRC-8 of the clear data: unknown |

So it is OpenCV `stereoCalibrate` + `stereoRectify` output at 2000x1500. Samsung's
`vendor/firmware/dual_cal_wide_swide.bin` and `dual_cal_wide_tele.bin` (760 bytes) are float32
templates, nearly identical for both pairs (4032x3024, fx 3032/1593, cx 2016, cy 1512, a few
distortion terms), not per-unit data: the real calibration of the S20+ modules is in the
camera EEPROM, to read on the device. Next: find the per-unit Samsung dual calibration (EEPROM
or sysfs), work out the last byte (or whether nezha's `libmiphone_capture_depth.so` checks it),
then write our `GetInstance` holder and a converter to this layout.

### Adaptation for the device test (10/12/2026)

Everything of plan step 0 is built so the portrait mode can be tried on the phone and fixed from
its logs. Nothing below has run on the device yet.

- **Logical camera** (config `logical <as> <role> <master> <slave>`, `src/config.{h,cpp}`,
  `src/provider.cpp`): `logical 3 61 0 2` in `hyos_micam.conf` hands the framework camera 3 (61 until 11/12: the core drops ids past the camera count), Xiaomi
  role 61 (the rodin `DualBokeh` mode's bokeh camera), with the Samsung wide 0 characteristics plus
  `LOGICAL_MULTI_CAMERA`, physical ids `100` (Samsung 0, hidden behind the seamless zoom camera
  under id 0) and `2` (the ultra wide camera, handed over under that id; its 21 in `camera 2 21` is the role) and sensor sync
  `APPROXIMATE`. Its physical characteristics are the processed ones of camera 2 and Samsung's
  raw ones of camera 0. It conflicts with cameras 0 and 2 both ways. With two more MIVI mock
  cameras after it, the mock ids move from 3, 4 to 4, 5.
- **Two sessions** (`DualSession`, `src/session.cpp`): opening camera 3 opens Samsung 0 and 2
  side by side. Streams with physical id 2 go to the slave, the rest to the master (physical id
  cleared). Each request is split by stream; the core sees the master's shutters and metadata and
  only the buffers of the slave (a slave request error becomes per-buffer errors). The master's
  results carry `activePhysicalId` "100". Settings go to both, a slave physical setting replaces
  them on the slave.
- **Calibration bridge** (`nezha/nezha_adapter.cpp`, `libhyos_nezha.so` installed as
  `/odm/lib64/libhyos_nezha.so`, the path rewritten in the two nezha files that open it; the main adapter stays on `/vendor/lib64`): nezha's
  `GetInstance` layout (manager 6 slots, customization 14, holder 115), checked in the
  disassembly: capdepth calls manager slot 2 `Init`, slot 4 `GetHolderInstance` (shared_ptr through
  x8), holder slot 113 `findDualCamCaliData(main, aux)` (vector through x8) and slot 94 in
  `ProcessDepth` (result unused); libmetatagwrapper calls slot 3 `GetCustomization` (a plain
  pointer) and customization slot 9 `convertNameToId`, forwarded to our main adapter's table.
  Other slots log their first call and return 0. The calibration is
  `/data/vendor/camera/com.xiaomi.dcal.hyos.data` when present, else
  `/odm/etc/camera/com.xiaomi.dcal.hyos.golden`, which the stack fills with nezha's
  `w_07.u_07` factory file: the pipeline can run, the depth will not match the S20+ geometry.
- **Stack** (`scripts/micam_stack.sh`, recipe `blobs/nezha`): nezha's `capdepth` and `capbokeh` in
  `plugins/capture`, the seven nezha-only libraries of their closure (they win over rodin
  names), the four `dualcam_*_params_pro.json`. Our `dualbokehsnapshot.json` replaces rodin's:
  `SourceBuffer0:3` (master YUV) → virtual → capbokeh in 0 and capdepth in 0, `SourceBuffer1:3`
  (slave YUV) → capdepth in 1, capdepth out 0 (Y16) → capbokeh in 1, capbokeh out 0 → filter →
  movie effect → watermark → swjpeg → `SinkBuffer0` (rodin's SDK child pipeline), capbokeh out 1
  (no blur) → filter → swjpeg → `SinkBuffer1`. The DualBokeh stream configuration gains a slave
  YUV ZSL stream (`bokehSig` 2, `stream_prop` 13), and the role 61 photographers take `[35, 35]`
  (one YUV per camera, master first) instead of the merged single format. The preview keeps the
  rewritten rodin graph (scaler only, no live blur).
- **Probe**: `--physical <id>` puts the extra YUV streams on a physical camera; the kit's
  `--cameras` takes `3:2` (`61:2` before 11/12) for it.

Guesses the device test settles: source port 3 for YUV in a two-camera graph, the order of the
photographer's two formats, whether the core maps `bokehSig` 2 to physical id 2, whether nezha's
plugins and rodin's core share `MiImageBuffer`/`ProcessRequestInfo` layouts, and what the missing
Qualcomm bokeh metadata (`com.xiaomi.camera.bokehCaps.info`, `bokehConfig.*`) changes.

Device result (11/12/2026): the probe on `61:2` passed, 60 of 60 frames at 26.1 fps with both
sensors streaming. Our nezha-layout library first sat at `/odm/lib64/libmicamera_adapter.so` and
shadowed the main adapter, since the vendor linker searches `/odm/lib64` before `/vendor/lib64`. It is
now `/odm/lib64/libhyos_nezha.so`, and the stack rewrites that path in nezha's `capdepth` and
`libmetatagwrapper` (the only two files with it). Note also that capdepth names
`/odm/lib64/libmetadataHelper.so`.

Test steps: `bash scripts/micam_test_kit.sh y2slte prepare`, then
`bash scripts/micam_test_kit.sh y2slte run --cameras "3:2"` (both sensors through camera 3,
logs in `out/micam-adapter/y2slte/test-logs/`), then `run --app` and the portrait mode in the
camera app.

## The plan

0. **nezha first (owner, 10/12/2026):** load nezha's `capdepth`/`capbokeh` (with their libraries
   and the bridge above) in the camera service and run them on a main + ultra wide pair; this
   needs a Xiaomi dual calibration (layout above), from the S20+ module data. The steps below are the
   fallback and the parts nezha does not cover (live preview blur).
1. **Depth source.** The S20+ has a ToF camera (Samsung camera 4, 640x480,
   `docs/camera-hyperos.md`): real depth, no model needed. To check on the device: its
   characteristics (output format, lens pose and intrinsics relative to camera 0) and whether
   0+4 stream together (0+52, 0+2 and 0+1 do, `modules/exynos990/camera/tests/concurrency_test.c`).
   Fallbacks: stereo with the ultra wide (0+2), or a segmentation model (`docs/npu-eden.md`).
2. **Rendering** (`modules/exynos990/micam_adapter/plugins/bokeh/bokeh.{h,cpp}`, done on the host,
   below).
3. **Depth registration**: the ToF map warped into the main camera's view, upsampled with the
   photo as the guide so its edges follow the subject.
4. **Integration**: the bokeh logical camera in the adapter, our nodes in place of `capdepth` and
   `capbokeh` (and later `midualbokehstream` for a live preview blur), the aperture and focus
   point from the app's request.

## Renderer (10/12/2026)

`render(in, depth, params, out, stats)`: an NV12/NV21 frame and an inverse-depth map (1/m, any
size, 0 = no measurement, kept in focus) give the frame as a wider aperture would have taken it.

- Thin lens: the circle of confusion radius is `strength / N * |n - n_f| * width` (inverse depth
  `n`, focus `n_f` read as the median around the focus point, or given), capped at `maxRadius`.
  `strength` 0.04 means a 4 %-of-width radius for a subject at 1 m against infinity at f/1, the
  look of a full-frame portrait lens; the phone's own lens gives about a hundredth of that.
- A reduced linear-light layer (scale so the largest radius fits a 16-pixel gather), with a
  highlight boost so clipped lights spread into bright discs.
- Scatter-as-gather over a disc: a sample reaches a pixel inside its own circle, weighted by the
  inverse of the circle's area; a sample farther than the receiver only inside the receiver's
  circle, so the background does not bleed over a sharp subject while a blurred foreground
  spreads over what is behind it.
- Full-size blend with the sharp frame by the circle size, with a joint bilateral upsampling of
  the blurred layer (weights also fall with the circle difference), so no subject colour rings
  the background.

Test `tests/bokeh_test.cpp` (step `bokeh-test` of `scripts/micam_adapter_build.sh`), 1600x1200
scene with a quarter-size depth map: subject unchanged (0.00 levels), background detail 25.0 →
0.11, ring next to the subject at the background level (152.0 against 152.2) and grey (128/128),
subject edge kept, a light source spread into a 29-pixel disc (circle 28.8), foreground blurred,
pixels without depth unchanged, f/8 blurs less than f/2, in place equals out of place, a focus
point without depth refused. Timing on the host (4 cores): 1.1 s at 1600x1200, 1.7 s at
4032x3024 (scale 8); the GPU version comes after the device integration.

Not tested on the device; no plugin uses it yet.

Camera id (11/12/2026): in the first app run (`test-logs/20261211T005502Z`) the app asked for
the bokeh role 61, but cameraserver listed only 5 cameras and the portrait mode fell back to
camera 0. The MIVI core's `CameraManager::initialize` asks `getDeviceInterface` for the ids 0 to
the camera count minus one (4 cameras: 0..3), not for the ids `getCameraIdList` returns; id 3 was
unknown (`getDeviceInterface error for camera device 3`) and camera 61 was never opened. The
logical camera is now framework id 3, and the adapter logs an error for any id past the count.

Second and third app runs (11/12/2026, `test-logs/20261211T010316Z` and `20261211T011138Z`):

- Camera 3 opened, then the core aborted in `getSensorActiveSize(65535)` (`map::at`): the bokeh
  policy (`buildFinalInternalStreamConfigInfoBokehOverride` in `libmicamera_hal_policy`) reads
  the static tags `xiaomi.camera.bokehinfo.masterCameraId[1X]`/`slaveCameraId[1X]` (byte) and
  `masterOptimalSize[1X]`, `slaveOptimalSize[1X]`, `optimalPictureSize[1X]` (int32 WxH for 4:3,
  16:9, 20:9; `decideCaptureSize` sizes every bokehSig stream from them). They were missing
  (`get phy camera id failed!`). `hyos_micam.conf` now declares them on the logical camera
  (master 0, slave 2, master 4032x3024, slave 1920x1440), and the adapter reports the physical
  id of a Samsung camera reached through a handed logical camera (Samsung 0 through 20 is 0).
- With the tags the session was configured (2+2 streams), but the preview stayed black: the
  core takes the last stream of the preview format per camera as the preview source, and in
  DualBokeh that was the ZSL stream, so the preview requests carried only the ZSL buffers
  (`inputBuffers:0`, ERROR_RESULT). `scripts/micam_stack.sh` now puts the ZSL streams first in
  the DualBokeh stream configuration (not tested). The 4032x3024 realtime master stream also
  exhausted the ION camera heap; a smaller realtime size may be needed.
- Leaving portrait crashed the service in `MiDualCamBokehPlugin::isEnabled(MiaParams)` called
  from rodin's `MiaNode::flush`: nezha's plugins are not binary-compatible with rodin's engine
  (as noted in `docs/micam-adapter.md`). Slot map (vtable index after offset-to-top and
  typeinfo):

  | rodin | nezha | method |
  |-------|-------|--------|
  | 0-2 | 0-2 | initialize, preProcess, needPreProcess |
  | 3, 4 | 5, 6 | processRequest(PRI*), processRequest(V2*) |
  | 5, 6 | 3, 4 | unknown (`bool*` 4th argument) |
  | 7 | 7 | customizeOutBufferFormats |
  | — | 8 | extra (returns a zeroed 48-byte object by sret) |
  | 8-14 | 9-15 | postProcess, flushRequest, destroy, isEnabled, reset, unknown×2 |
  | 15, 16 | 16, 17 | destructors |
  | 17-19 | 18-20 | ImageParams → MiImageBuffer, isPreProcessed, supportPreProcess |

  The structures differ too: nezha's `ImageParams` has 16 more bytes before the stride fields
  (rodin stride/scanline at +40/+44, planes at +96; nezha at +56/+60 and +112, plus a second
  per-plane pointer array at +152), and its `MiImageBuffer` is larger. Running capbokeh and
  capdepth under rodin's engine needs a wrapper plugin that exposes rodin's vtable and
  translates the request structures, or the bokeh nodes stay out of the graphs.

## Our rodin-ABI portrait plugins (11/12/2026)

Path A of the slot-map finding above: instead of loading nezha's `capbokeh`/`capdepth` plugins
under rodin's engine, `modules/exynos990/micam_adapter/plugins/portrait/` builds our own two
plugins with rodin's ABI, under the same names (`com.xiaomi.plugin.capbokeh`,
`com.xiaomi.plugin.capdepth`), so the nezha graphs stay unchanged.

- `rodin_plugin.h`: rodin's plugin interface (vtable order, `ImageParams` 224 bytes,
  `ProcessRequestInfo`, provider template exporting only `miviconnect`).
- `nezha_bokeh.h`: the C API of nezha's `libmiphone_capture_bokeh.so`, read from the
  disassembly of nezha's `MiDualCamBokehPlugin` (the library's strings are obfuscated and
  nothing about it is public):
  - every entry point takes `void** handle`: `MialgoCaptureBokeh{PreLaunch,Launch,Process,
    PreDestory,Destory}`;
  - PreLaunch (56 bytes): +8 `/odm/etc/camera/dualcam_prebokeh_params_pro.json`, +16
    `odm/etc/camera`;
  - Launch (40 bytes): +0 `/odm/etc/camera/dualcam_bokeh_params_pro.json`, +8/+12 main
    width/height, +24/+28/+32 gain map width/height/stride (zero without one), +36 mode (0);
  - Process effect (48 bytes): +0 blur level (nezha: aperture → level table, default 11), +4/+8
    focus point, +36 output length written by the library, +44 = 4;
  - Process images (72 bytes): main in, depth in (required) and its length, main out, pointer
    to the effect's +36, optional gain map in/out and EVX in, +64 float 1.0;
  - `AlgoMultiCams::MiImage` (128 bytes): format (1000 Y8/Y16, 2000 YUV_420_888, 2001 NV21, 4000
    RAW16), width +4, height +8, planes +12, strides +16, scanlines +32, plane pointers +64,
    fds +96;
  - nezha's depth packet keeps its valid length at +148.
- `capbokeh.cpp`: loads the library once, launches it per main size, runs Process with the blur
  level from `persist.vendor.camera.hyos.bokeh.level` (default 11) and the focus at the centre;
  with no depth (length 0) or a library failure, output 0 is a copy of the main frame. Output 1
  is always the main frame. Logs under `HyosCapbokeh`.
- `capdepth.cpp`: a stand-in until nezha's depth API (`libmiphone_capture_depth.so`, a 30 KB
  init structure with the dual calibration and rich per-frame metadata) is rebuilt: it writes an
  empty depth packet, so the portrait photo comes out without blur while the chain is tested.

`scripts/micam_adapter_build.sh` builds and audits both (ARM64, `miviconnect` only) and publishes
them in `odm/lib64/camera/plugins/capture`; `scripts/micam_stack.sh` installs them instead of
nezha's plugins and adds `libmiphone_capture_bokeh.so`. Adapter build and kit preparation
passed (kit has both plugins, the library and the four `dualcam_*_params_pro.json`); not run on
the device.

## Fourth app run: the dual camera preview lookup (11/12/2026)

Run `20261211T082534Z` (kit with our capbokeh/capdepth): entering portrait gave a blurred preview
(the app's transition frame: no preview frame ever arrived). The core logged
`getCurrentPreviewStreamsOverride() masterId:0, slaveId:2, type: 0, format:[35, ], streams size 0`
on every request, so the preview requests carried only the ZSL buffers (4032x3024, which also ran
the ION camera heap out of memory: `alloc_modern(..., 18289152, ...) failed`). Moving the ZSL
streams first (previous run) changed nothing.

Cause, from rodin's `libmicamera_hal_policy.so`
(`DeviceSessionPolicyImpl::getCurrentPreviewStreamsOverride`): when the request carries tag
`0x1a0000`, the policy walks the role's preview formats (phgType 0 in `mivistreamformat.json`,
which we rewrite to 35) and looks streams up only for MediaTek formats:

- `0x1000` (NV12): `getCurrentPhyStream(camera, format, size)` with the size kept per camera;
- `8222` and Y8 (`0x20203859`): `ConfigWraper::getPhyStream(camera, lambda)`, the first stream of
  that camera with that format and without stream property bit 20 (`InternalStreamInfo+62`);
- anything else, YUV 35 included: no stream.

The single camera modes take another path and found their YUV stream. Stream properties are a
`std::bitset<24>` at `StreamWraper+384`; `stream_prop` N sets bit N, isZSL bit 10, and
`createInternalStream` adds bit 9 always, bit 16 and bit 20 from `InternalStreamInfo` flags.

Fix in `scripts/micam_stack.sh` (not tested on the device): the `movz w9, #8222` at `0xb58d8` of
the policy library becomes `movz w9, #35` (checked before patching), so YUV takes the by-format
lookup, and the DualBokeh realtime streams (stream_prop 17) go first again so they are the first
YUV stream of each camera. The realtime master stream stays 4032x3024 (the bokeh branch of
`decideCaptureSize` gives the master its sensor active size for every stream), so the ION heap may
still run out.

Run `20261211T084431Z` (8222 compare patched to 35, realtime streams first): the portrait
preview worked (`streams size 2`, `inputBuffers:2` on every preview request), but the photo
stalled: the photographers (`getCurrentCaptureStreams`, DualBokeh: `masterFormat:35
slaveFormat:35`) use the same lookup lambda (first stream of the camera with the format, without
bit 20), so they took the realtime streams too, `findZSLQ()` failed on them and our
capbokeh/capdepth never got the photo. The ZSL-first order had the opposite problem (the preview
took the ZSL streams). So the two now differ by format: the DualBokeh realtime streams are NV21
(17, what the Samsung HAL writes anyway), role 61's preview format (`PrevStreamFormat`
prevType 0) is 17 and the policy patch turns the 8222 compare into 17 (`movz w9, #17`); the ZSL
streams and the photographer formats stay 35. Kit re-prepared, not run yet.

Run `20261211T084849Z` (NV21 realtime streams): the Samsung HAL refused the portrait session
(`Not supported image format(0x11) usage(0x20033)`, `configure_streams -22`), so the app closed
the camera (`onCameraAbnormal`). The adapter (`src/session.cpp`, `halFormat`) now hands NV21
output streams with CPU usage to the HAL as YCbCr_420_888 (which it fills as NV21) and reports
the core's own format back (`overrideFormat`). Adapter rebuilt (host tests passed), kit
re-prepared; not run yet.

Run `20261211T085400Z` (NV21 at the HAL as YUV): live portrait preview (`streams size 2`), and
the photo took the ZSL streams (no `findZSLQ` failure), but it stopped in the engine: the bokeh
MFNR photographer (6 frames per camera) sends the frames of both cameras to source port 4
(`streamId:65540->portId:4`, as rodin's `SourceBuffer0:4 -> Bss`), and our graph read port 3, so
`virtualInstance0` waited for its input until the service was stopped (the app kept the
thumbnail, "provider died"). The graph now reads port 4 on both sources; kit re-prepared, not run
yet. 64 ION allocations still failed in that run.

## Camera memory on the Samsung side (11/12/2026, read-only check)

Checked offline in the LineageOS kernel source and the run 7 log (20261211T085400Z); nothing changed.

- `exynos9830-rmem.dtsi` reserves `camera_heap` (`size = <0x22F00000>`, 559.9 MiB, `ion,recyclable`).
  `need_ion_rbin_heap()` returns false above 8 GB (`CONFIG_ION_RBIN_ONLY_FOR_UNDER_8GB=y` in the y2s/y2slte
  configs): on a 12 GB S20+ 5G the recyclable flag is dropped and the heap is a fixed carveout. The test
  y2slte (SM-G985F) has 8 GB (MemTotal 7,592,348 kB; the core logs `sysTotalRam=7774564352`), so there it
  stays a recyclable RBIN heap, lent to the system while the camera does not use it. Not yet confirmed on the
  device (dmesg/debugfs). (First written as "12 GB, fixed carveout" for both; corrected after run 9.)
- The Samsung HAL (`libexynoscamera3.so`, `m_setAdaptiveReservedBuffers`) plans its "reserved" buffers to fill
  that heap: `totalReservedBuf` reaches 571,136 KB per session (heap: 573,440 KB). Beyond that it logs
  `Realloc with ion ... alloc ion memory instead of reserved memory` and allocates from the normal ION heap.
- The 64 `Out of memory` lines of run 7 are exactly those first attempts (32 `exynos_ion_alloc` + 32
  `alloc_modern` on the same calls, 18,289,152-byte CAPTURE_CB_BUF/YUV_CAP_BUF buffers); each is followed by a
  successful fallback allocation. They are not what stopped the photo (that was the source port 3 vs 4).
- rodin's core already scales its buffer counts by RAM (`PsiMemMonitor::getTotalRAM`, loads
  `mivivendorstreamconfig_8g.json` on 8 GB devices: DualBokeh BufferLimitCnt 8 -> 7, snapshot queue 30 -> 19).
  nezha's DualBokeh uses 10 / 28. On the 8 GB y2slte the core already loads the `_8g` table
  (`initializeJsonPath ... mivivendorstreamconfig_8g.json`), which our stack rewrites like the default one.
- Still unexplained in the same log: 8 `gralloc: Failed to allocate buffer` lines.

## Eighth app run (20261211T214217Z): first portrait photo, colors swapped

- The source port 4 fix worked: the photo went through `CapbokehInstance` (both outputs) and swjpegencode, and the
  app logged `onPictureTakenFinished: succeed = true` (one photo, no blur: the depth is still the stand-in).
- Red and blue were swapped. The DualBokeh photographer takes its frames from the ZSL queue
  (`selectZSLFrames ... fwkFrame:580 Consumer list: 567 ... 572`), which the preview requests fill, while the
  adapter only swapped the chroma of STILL_CAPTURE frames to NV12 (the Samsung HAL fills YCbCr_420_888 as NV21,
  rodin's plugins read it as NV12).
- First fix: a session with an NV21 (17) stream is a portrait session, and its YCbCr_420_888 output streams (the
  ZSL ones) got every frame swapped to NV12 on the result thread. Run 9 (live logcat
  `test-logs/live-20261211T214853Z`, tombstone_40): after a few minutes the service aborted in
  `RealtimePostProcessor::buildInputPreviewFrame` (`vndFrame:64 null buffer with streamId:65538`, the master
  realtime stream), with the core's thread pool backed up (`task queue size 23`). Not proven to come from the
  swap, but it added two full chroma swaps per preview frame under the session lock.
- Current fix (built, in the kit, not yet run): the portrait ZSL streams are never swapped
  (`StreamEntry::keepNv21`, STILL_CAPTURE frames included, so the photo never mixes the two orders) and our
  capbokeh swaps its main input from NV21 to NV12 once per photo before rendering.

## Run 10: hardware watchdog reset while opening the portrait mode

Samsung reset reason `WPON`; `last_kmsg` ends in ordinary battery and panel lines, without a panic, then the
bootloader; the kit's logcat stopped 6 s after the camera opened in photo mode (later lines were lost in the
page cache). The run 10 changes (capbokeh swap, no adapter swap) do not run before a photo, and run 9 opened the
portrait mode several times, so the cause is open. `load_test_device.sh` now syncs every 2 s; run 11 repeats it.

## Run 11 (20261211T220001Z): no reset; the photo never reached capbokeh

- No reset this time. Two portrait photos reported `onPictureTakenFinished: succeed = true`, but neither was
  saved in DCIM, and neither our capdepth nor our capbokeh logged a request (nor in run 8: its saved JPEG and the
  "photo went through capbokeh" note above were wrong, only the pruned links had been seen).
- The engine got the photo's 12 frames, 6 from camId 0 (4032x3024) and 6 from camId 2 (1920x1440), all on
  SourceBuffer0 port 4; virtualInstance0 finished, and capdepth waited for its input 1 from SourceBuffer1, which
  never gets a frame. rodin's own graph feeds its depth from `SourceBuffer1:1` through RAW-to-YUV selection.
- Fix (`micam_stack.sh`, in the kit; run 12 started): the SourceBuffer1 link is gone, capdepth reads only
  virtualInstance0's output (all 12 frames). The stand-in ignores the missing slave input; the real capdepth
  will have to pick the camId 2 frame from that multi-frame input.

## Run 12 (20261211T220801Z): the whole portrait photo graph runs

- One portrait photo (IMG_20261211_190634): virtualInstance0, our capdepth (`master ... slave none`, empty
  depth), our capbokeh (`no depth (packet length 0): the photo goes out without blur`), both swjpegencode
  instances and the pipeline all logged `process finish`; no crash, no reset.
- The JPEG saved in DCIM is 1440x1080: the app's quickview. As in the photo mode, the full-size result goes
  through IBGService, which the kit does not provide, so the encoded 4032x3024 bokeh JPEG (and with it the colors
  of the capbokeh swap) can only be checked with the port module in a vendor image.
- Next: the real capdepth (nezha's `libmiphone_capture_depth.so`, picking the camId 2 frame from the 12-frame
  input), then a vendor image test for the full-size photo.

## nezha depth library API (11/12/2026, from nezha's com.xiaomi.plugin.capdepth.so)

`libmiphone_capture_depth.so` takes `aisp_json` objects: nlohmann::json 3.11.x (Niels Lohmann, MIT) in a
renamed namespace, same 16-byte node layout. Our capdepth builds them with the header from
github.com/nlohmann/json (tag v3.11.2, pinned in `scripts/dependencies.sh`, compiled with `JSON_NOEXCEPTION`).

- Calls, in nezha's order: `MialgoCaptureDepthPreLaunch(void **handle, json *)`, `Launch(void **, json *)`,
  `Process(void **, json *in, json *out)`, `Destory(void **)`, `PreDestory(void **)`. nezha destroys and
  launches again when the size changes, and releases everything after a failed process.
- PreLaunch: `aisp_json_version` 65536, `json_filename` (256 uint array, the C path)
  `/odm/etc/camera/dualcam_predepth_params_pro.json`, `asset_path` `/odm/etc/camera`.
- Launch: `calib_buffer`, `calib_buffer_2`, `calib_buffer_3` (10000 bytes each), `calib_buffer_size`,
  `json_filename` `/odm/etc/camera/dualcam_depth_params_pro.json`, `main_img_w/h`, `is_mirrored_input`,
  `is_mdbokeh`, `frame_info` (1 = 4:3), `main_sensor_type` (wide 1), `aux_sensor_type` (ultra-wide 2),
  `main/aux_sensor_mode` 0, `depth_type`, `simulation_info`.
- Process input: `init_params` (`user_interface` {af_code, aperture = blur level, tof, motion_flag,
  phone_orientation, face_info {face_num, face_rect[50], face_bright[50], face_angle[50], skin_color[50]}, tp,
  af_rect}, is_single_camera_depth, is_hot_mode, dst_path, c_short_name, is_user_touch, hdr_triggered,
  se_triggered, madrid_mode, banding_tag, synchronize_gap, motion_speed, lux_idx, full main/aux sizes,
  zoom_ratio), `main_yuv_params` {plane_count, img, crop_region, aisp_crop, deghost_mask, iso,
  is_deghost_triggered} and `slave_yuv_params` {img, crop_region, iso}. `img` = {format, pattern, elem_type,
  width, height, pitch[4], fd[4], plane[4]}; NV12 is format 205 (YUV_420_888), Y16 is format 6, elem 3. NV21
  is refused, so capdepth copies the chroma of both frames into NV12 buffers.
- Process output: `img` (the depth plane, 152 bytes into the packet), `out_valid_size` (152 on input, read back),
  `error_codes[10]`. capdepth writes the 152-byte packet header capbokeh reads (tag 128, size 152, focus point,
  blur level, depth size, 4, 131, valid length at +148).
- The library logs under the tag `DCB_Capture_Depth` (its strings, model names included, are encrypted in the
  file; `persist.vendor.camera.capturebokeh.loglevel` sets the detail).

### Runs 13 and 14 (11/12/2026)

- Run 13 (20261211T225146Z) did not reach the portrait mode: the app was opened from the lock screen, and when the
  activity was recreated at the unlock it closed the camera and never reopened it (module `departed`). Test with
  the phone unlocked, opening the camera from the home screen.
- Run 14 (20261211T230228Z): three portrait photos. PreLaunch (19 ms) and Launch (3 ms) passed with the logged
  parameters; Process returned 1103300 in 1-3 ms. The library's log: `stat model:
  /odm/etc/camera/dualcam_capture_calib.minn failed` (its stereo calibration model), so the depth node did not
  initialize. capbokeh got no depth and saved the photos without blur; no crash.
- Fix (kit, run 15 started): `micam_stack.sh` installs the nezha `dualcam_capture_*` models (calib, blend, mono,
  three nnstereo) and the `mialgo_depth_cl.bin` / `miphone_capture_bokeh_cl.bin` OpenCL program caches; the
  recipe in `blobs/nezha/proprietary-files.txt` lists them. Open: the models are named `quant_npu`/`quan16`
  (built for nezha's NPU) and the OpenCL caches may be Adreno binaries; the mage runtime warned that the Adreno
  `clGetDeviceImageInfoQCOM` symbol is missing (harmless on other GPUs, its log says).

### Runs 15 and 16 (12/12/2026)

- Run 15 (20261212T001239Z): no portrait photo was taken; nothing to read.
- Run 16 (20261212T001350Z), two portrait photos: **the nezha depth library works on the S20+**. With the stereo
  models in place, `MialgoBokehDepthProcess` returned 0 in 82-89 ms (12 YUV frames, master 4032x3024, aux
  1920x1440), compressed depth packet ~0.48 MB (valid length 499617/501368), all ten error codes 0. The NPU-named
  models ran on the CPU/GPU path; the OpenCL caches raised no error. The calibration is still nezha's golden
  file, so the depth geometry is the Xiaomi 17 Ultra's.
- The bokeh library then failed (Process 1102300): `stat model: odm/etc/camera/headseg_1536_trimap.minn failed`
  (matting model, so `ParseDepth` -> `CalInterface` failed) and `read kernel bin from /odm/etc/camera/norm_circle.bin
  failed` (bokeh shape kernel). Photos saved without blur.
- When the portrait session closed, the service crashed in `MialgoCaptureBokehDestory` (SIGSEGV, read of a freed
  object at handle+264). Our capbokeh called `PreDestory` and then `Destory`; nezha's
  `MiDualCamBokehPlugin::DestroyBokeh` calls `Destory` first and `PreDestory` after it, on the same handle.
- Fixes (kit, run 17): capbokeh destroys in nezha's order; `micam_stack.sh` installs `headseg_1536_trimap.minn`,
  `headseg_1024_trimap.minn`, `norm_circle.bin`, `bokehmodel.data`, `mage_qcom_capture_bokeh_cl.bin` and
  `HIS_LensConf.json` (recipe updated; kit 319M).

### Run 17 (12/12/2026)

- Two portrait photos, no crash: the session closed cleanly (`Destory 0, PreDestory 0`). Depth again 0 in
  80-87 ms.
- The bokeh library now finds every asset, but its pre-launch matting model (`headseg_1536_trimap.minn`, named in
  `dualcam_prebokeh_params_pro.json` with `"key": "dlc_minn_123"`) is a QNN DLC: the MiNN header after offset 0x1e
  is XORed with that key, and the executor that opens it is `QnnExecutorImplV2330`, which failed with
  `m_interface is null` (no QNN backend library on Exynos). ParseDepth -> CalInterface failed with it, Process
  1102300, photos without blur. nezha ships the QNN backends in `/odm/lib64` (`libQnnHtp.so`, `libQnnGpu.so`,
  `libQnnCpu.so`, ...); only the CPU one could run here, and the model is quantized for the HTP.
- Run 18 (kit only): `micam_stack.sh` sets `isModelLaunch` to 0 in the installed pre-bokeh params, so the bokeh
  runs on the depth map alone. Open: a non-QNN matting (QNN CPU backend, or our own model on the Mali / EDEN NPU).

### Runs 18 to 22 (12/12/2026): the depth packet format

- Run 18 (matting off): same failure without the QNN error, `ParseDepth` -> `CalInterface failed`.
- `CalInterface` (bokeh library, around 0x44c2a4) decodes the input depth into a `depth_info` buffer with
  `MialgoDeCodeData` (key string shared by both libraries; it passed) and searches the result for an
  `MCBOKEHINTF` block, then for `MCINTERFACE`; neither found -> `CalInterface failed` (parse_depth.cpp:1434).
- The libraries' strings are encrypted on disk; run 21 copied the decrypted read-only data of both from the kit
  camera service (`/proc/<pid>/mem`, read-only; kept in `out/analysis/micam-portrait-abi/memdump/`, not in git).
  The depth packet is a tagged container: `MCBOKEHSOT`, `MCBOKEHINTF` (the photo parameters, 320 bytes),
  `MCBOKEHSTEREO`, `MCBOKEHEOT`, with `MCBOKEHMAINYUV`/`MCBOKEHAUXYUV`/`MCSAMPLINGAUX` in other modes; the bokeh
  library adds its own (`MCBOKEHDEPTH`, `MCBOKEHPARAMS`, masks, `MCBOKEHENCRYPT`, ...).
- Run 22 logged the packet: `MCBOKEHSOT` in clear at +152, the rest encoded (the first 24 encoded bytes equal in
  both photos: the `MCBOKEHINTF` tag and length).
- Cause: nezha's `ProcessBokeh` moves the depth image's `plane[0]` 152 bytes on, past the header, before
  `MialgoCaptureBokehProcess`; ours passed the packet from the header, so the decoding started 152 bytes early.
  Fixed in capbokeh (run 23).

### Runs 23 and 24 (12/12/2026)

- Run 23: the photo was taken in Photo mode; no portrait session.
- Run 24, two portrait photos: **`MialgoCaptureBokehProcess` returned 0** (20 and 12 ms) with the plane past the
  header, and appended 32 bytes of bokeh data. The library logged the effect parameters it decoded from
  `MCBOKEHINTF` (aperture 11, tap point 2016,1512) and three non-fatal `CalSunWithCache2/3/4 failed` (optional
  blocks: matting, EVX, spot). No crash, session closed cleanly. The saved file is still the 1440x1080 quickview
  (the full-size photo needs IBGService), and 12-20 ms for a 12 MP render is short, so run 25 logs how much the
  render changed the luma (64x48 grid).

### Runs 25 and 26 (12/12/2026): the stereo depth needs QNN

- Run 25: `render changed the luma by 0.00 on average, 0% of 3072 samples`: the bokeh library copied the image.
  The bokeh log (level 5, `persist.vendor.camera.capturebokeh.loglevel` set as root) explains it:
  `CalSun tag(MCBOKEHDEPTH) offset(-1)` (and AIMASK, MIMASK, MATTING), then
  `DepthTriggered: 0, input_aperture:11. Only save bokeh buffer to depth buffer!`.
- The depth library had zeroed its output: `min_distance 19.549999`, `distance overflow detected, depth will be
  set to zeros !`. It estimates the subject distance from the focus position and capdepth sends `af_code=0` (and
  `lux_idx=0`); every portrait photo since run 20 hit it. Its earlier "success" (Process 0 in ~80 ms) was this
  early exit, not a stereo depth. The real fix is the true `af_code` (from the Samsung HAL's focus distance,
  converted to nezha's VCM scale); for now the library's own debug switch
  `persist.vendor.camera.capturebokeh.ignoredistance=1` was set as root on the test unit (persist; to be reset).
- Run 26 (distance check off): the stereo depth now runs and fails at once: `Calib flow Launch on QNN`, mage's QNN
  executor `Unable to load backend, dlerror : dlopen failed: library "libQnnHtp.so" not found`, then
  `CalibMatchPoint failed`, `CalibAndRectify Run failed`, Process 1102300. The calibration
  (`dualcam_capture_calib.minn`), stereo (`nnstereo`) and blend models all run through QNN on the Hexagon DSP.
- mage (Xiaomi's engine, statically linked in both libraries) also has SNPE, XNN, MNN, MediaTek Neuron and Mali
  OpenCL code, and a helper maps backend 0/1/2 to "cpu"/"gpu"/"npu" (depth library 0x393e70); the `paramPlatform`
  values of the json (all 1) chose the HTP library. nezha ships `libQnnCpu.so`, `libQnnSystem.so` and
  `libQnnModelDlc.so` (only libc/libm/libdl/liblog), so run 27 (kit only) ships them and sets every model platform
  value to 0 to see which backend mage loads. The models are quantized for the HTP (quan8/quan16), so the CPU
  backend may refuse them; if so, the stereo depth needs another runtime or our own model.
- Run 27: with the platform values at 0 the calibration flow logged `Calib flow Launch on SNPE`, but the models
  still opened `libQnnHtp.so` (same `m_interface is null`, Process 1102300): the backend comes from the `.minn`
  file, not from the json. The json goes back to nezha's values; run 28 installs `libQnnCpu.so` under the name
  `libQnnHtp.so` (with `libQnnSystem.so` and `libQnnModelDlc.so`), to see whether the QNN CPU backend accepts
  the models.
- Run 28 (12/12/2026): mage loaded the CPU backend under that name (`frame version not match qnn version ...
  qnn.v2.29.0 build_id: v2.33.104`), but `Backend Create failed, err : 1006`. The library's own message for it is
  `QNN_BACKEND_ERROR_UNSUPPORTED_PLATFORM`: it reads `/sys/devices/soc0/soc_id`, `ro.board.platform`,
  `ro.chipname` and `/proc/cpuinfo` and refuses a non-Qualcomm SoC. Not worked around (a Qualcomm SDK binary
  locked to Qualcomm platforms; the HTP-quantized models would also be slow on the CPU at 12 MP).
- **Conclusion:** nezha's stereo depth (calibration, stereo and blend networks) and its matting run only on
  Qualcomm's QNN runtime; the depth and bokeh libraries load and parse on Exynos, but no depth map can be made
  with them here. The bokeh renderer itself (depth map in, blur out) is not QNN, so it could still render a depth
  map made by other means if it is written into the packet as nezha's stereo stage does. The kit keeps the QNN
  experiment for now; `persist.vendor.camera.capturebokeh.ignoredistance` was set back to 0 on the test unit.
- **Paused (12/12/2026, owner's decision).** State: the portrait session, preview, photo graph, capdepth and
  capbokeh run end to end without crashes; the photo has no blur. Options kept for a resumption: our own stereo
  depth (main + ultra wide, S20+ calibration, on the Mali) written into nezha's packet for its bokeh renderer, or
  an open depth/segmentation model on the GPU/NPU. Also open: the real `af_code`, the S20+ dual calibration, the
  full-size photo (IBGService, vendor image test) and the diagnostic logs in capdepth/capbokeh.
