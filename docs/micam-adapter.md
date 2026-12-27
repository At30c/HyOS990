# Exynos adapter for the Xiaomi MIVI camera framework

Goal: run the Xiaomi MIVI camera HAL framework (provider, core, policy, algorithm engine and the
portable plugins) on the Exynos 990, so the HyperOS camera app gets its own pipeline (SAT zoom,
night, RAW HDR, SR, watermark, filters). The framework comes unchanged from the MediaTek
HyperOS 4 ROM of `rodin` (OS4.0.4.0.XOJCNXM); we write only `libmicamera_adapter.so`, on top of
the Samsung HAL3 module. Background and the plugin split: `docs/camera-hyperos.md`, section
"MediaTek reference".

Status: the chain is mapped (04/12/2026): core ↔ adapter ABI, structures, metadata model,
plugin loading and base class, platform plugins, configuration files, mode graphs, vendor
tags, the runtime flow (start-up, sessions, requests, DSAC), the system requirements (libraries,
services, files, properties, SELinux) and the engine customization library. Plan steps 1 to 4
are built and checked offline (04/12/2026, section "Implementation"):
- the ABI headers and the provider service;
- an adapter that hands the Samsung HAL3 cameras (list, characteristics with the Xiaomi roles
  and tags, vendor tags, torch) to the framework;
- the camera sessions over the Samsung camera3 devices.

The device test passed on 04/12/2026 (section "Device results"): the sessions ran 60 frames on
every camera, and the MIVI stack loaded on our vendor with the three cameras. With our stream
configuration (section "Stream configuration") the HyperOS camera app showed the preview and
took a photo through the MIVI stack, without the MIVI post-processing (step 5); the service then
crashed on a libui ABI mismatch, fixed but not retested yet. The port module
`vendor/Xiaomi MIVI camera` (section "Port module") is written and disabled.

## Why rodin and not nezha

- Same app on both ROMs (MiuiCamera 4.0.280.10).
- rodin's core, policy, engine and utility libraries have no platform dependency. nezha's core
  links the Qualcomm `libmetatagwrapper`, and its adapter pulls in CamX userland (Qualcomm
  gralloc, `cdsprpc`, `camxcoreutils`), so reusing the Qualcomm adapter with a fake
  `camera.qcom.so` is not practical.
- Link check (04/12): provider + policy + engine + 37 portable plugins resolve against the
  LineageOS y2s vendor and the HyperOS system, shipping 58 libraries from rodin. The only MTK
  libraries reached are `libmtkcam_metadata` and its deps, listed as NEEDED by plugins that import
  **no** symbol from them → empty stub libraries with the same SONAME.

## Service

rodin's `camerahalserver` (`/vendor/bin/hw/mt6899/camerahalserver`, 22-byte link from
`/vendor/bin/hw/camerahalserver`) is a small `main`: it reads
`persist.vendor.debug.camera.regHidlProvider`, registers the MediaTek side services (`IBGService`,
`IATMs`, `ICCAPControl`, `IUIEvent`, `IPostDevice`, `IISPModule`, `IAovService`, some on
`/dev/vndbinder`), then calls `micam::AidlCameraProviderIntf::CreateProvider("internal/0")` from
`libmicamera_aidl_provider.so` and registers the result as
`android.hardware.camera.provider.ICameraProvider/internal/0` (AIDL V2). It links
`libmialgoengine_custom.so`, `libmicamera_hal_policy.so` and
`libcom.xiaomi.hwadapter.postprocinterface.so` directly. We write our own `main` with only the
provider (and the Xiaomi `IBGService`, see below). The core reaches the adapter through
`getAdapterProviderInstance()` (the only symbol the core imports from `libmicamera_adapter.so`).

rodin's init service (`vendor/etc/init/camerahalserver.rc`): `class main`, `user cameraserver`,
`group audio camera input drmrpc sdcard_rw system media graphics`, `ioprio rt 4`,
`capabilities SYS_NICE`, `task_profiles CameraServiceCapacity MaxPerformance`. VINTF:
`manifest_cameraprovider.xml` (AIDL `android.hardware.camera.provider` V2,
`ICameraProvider/internal/0`) and `vendor.xiaomi.hardware.aidlbgservice-service.xml`
(`IBGService/default`).

## Entry points

- `std::shared_ptr<micam::IMicamProvider> getAdapterProviderInstance()` (C++, sret): the core's
  only import. In the MTK adapter the provider object has a second base, so the returned pointer
  is object+8.
- `extern "C" adapter::AdapterManager* GetInstance()`: a singleton reached through
  `dlopen("/vendor/lib64/libmicamera_adapter.so")` + `dlsym`, by `metadatautils`, `hal_policy`,
  `sensorpolicy`, `fps_checker` and most plugins (including the portable `arcsoftsr`, `sranchor`,
  `rawsuperlight_turbofusion`, `ldc`, `misat`, `skinbeautifier`...). Plugins therefore also use
  the adapter's `CustomizationIntf` (metadata, image buffers) and `PlatformInfoHolder`.
- `AdapterManager` methods: `int Init()` (returns 0), `CustomizationIntf* GetCustomization()`
  (raw pointer, lazily created, stateless), `shared_ptr<PlatformInfoHolder> GetHolderInstance()`
  (sret), `shared_ptr<FeatureSettingDec> GetFeatureSettingDecisionInstance(type)` (sret, one per
  type in a map).

## Interfaces (rodin ABI, virtual slot order)

Dumped with `modules/exynos990/micam_adapter/tools/vtables.sh` (reads the vtables of an ARM64
ELF that exports them; RELR keeps relative slots in place). Full dumps:
`out/analysis/micam-adapter/*.vt`. Slot 0/1 are the complete and deleting destructors.

- `adapter::AdapterManager`: `Init()`, `GetCustomization()`, `GetHolderInstance()`,
  `GetFeatureSettingDecisionInstance(miFs::FeatureSettingType)`.
- `micam::IMicamProvider` (10): dtor×2, `setCallback`, `getVendorTags`, `getCameraIdList`,
  `getDeviceInterface`, `notifyDeviceStateChange`, `getConcurrentStreamingCameraIds`,
  `isConcurrentStreamCombinationSupported`, `overrideVendorTagSection`.
- `micam::IMicamDevice` (11): dtor×2, `getResourceCost`, `getCameraCharacteristics`,
  `setTorchMode`, `open`, `dumpState`, `getPhysicalCameraCharacteristics`,
  `isStreamCombinationSupported`, `turnOnTorchWithStrengthLevel`, `getTorchStrengthLevel`.
- `micam::IMicamDeviceSession` (11): dtor×2, `constructDefaultRequestSettings`,
  `configureStreams`, `processCaptureRequest`, `flush`, `close`, `signalStreamFlush`,
  `isReconfigurationRequired`, `switchToOffline`, `repeatingRequestEnd`.
- `micam::IMicamDeviceCallback` (6): dtor×2, `processCaptureResult`, `notify`,
  `requestStreamBuffers`, `returnStreamBuffers`.
- `micam::IImageBuffer` (12): dtor×2, `getFormat`, `getWidth`, `getHeight`,
  `getBufStridesInBytes(plane)`, `getBufSizeInBytes(plane)`, `getPlaneCount`, `getBufferSize`,
  `getFd`, `getBufVA(plane)`, `getHandle`.
- `adapter::CustomizationIntf` (9): dtor×2, `createMetadata()`,
  `createMetadata(const camera_metadata*, OwnerShip)`, `convertNameToId`, `createImageBuffer`,
  `createMediator`, `isPrivateImageBufferFormat`, one default no-op.
- `adapter::MetaImplBase` (20; `MiMetadata` in `libcom.xiaomi.metadatautils` wraps a
  `shared_ptr<MetaImplBase>`): dtor×2, `remove(name)`, `remove(tag)`,
  `update(name, data, type, count)`, `update(tag, data, type, count)`, `update(MetaImplBase&)`,
  `update(map<tag, shared_ptr<Content>>)`, `toStringByTags` (default), `toString` (default),
  `dump`, `getMemoryInfo`, `isEmptyImpl`, `getEntryCountImpl`, `findImpl(name)`, `findImpl(tag)`,
  `cloneImpl`, `safeguardImpl` (default), `toAndroidMetaImpl`, `toAndroidMetaReleaseImpl`.
  Layout of the base: vptr@0, 16 zeroed bytes@8, `std::shared_mutex`@24 (144 bytes; `MiMetadata`
  takes it shared/exclusive from outside), derived data from 168. The Qualcomm implementation
  keeps an AOSP-style `CameraMetadata*` at 168; ours keeps a `camera_metadata_t*`.
  Return conventions seen from the callers in `libcom.xiaomi.metadatautils`:
  `findImpl` returns a 32-byte `MiEntry` by sret (tag@0, type@8, count@16, data@24; empty entry =
  all zero with type 6); `remove` returns int; `getEntryCountImpl` returns the count;
  `toAndroidMetaImpl` returns `const camera_metadata*`.
  `MiMetadata` (in `metadatautils`): impl `shared_ptr<MetaImplBase>`@0, a write cache
  `map<uint32_t, shared_ptr<Content>>`@16, a second map@40, `shared_mutex`@64. `update` writes
  only to the cache; `toAndroidMeta` flushes it with `update(map)` (slot 7) and then calls
  `toAndroidMetaImpl` (slot 18); `find` checks the cache first, then `findImpl` (slot 15).
  `Content` (40 bytes): `vector<uint8_t>` data@0, type@24 (u8), count@32.
  `MiMetadata(const camera_metadata*, OwnerShip)` creates the implementation through
  `GetInstance()->GetCustomization()->createMetadata(meta, ownership)`.
- `adapter::PlatformInfoHolder` (80): sensor data, face/ASD, shift/FOV/EIS data stores, sensor
  sizes, 3A policy, buffer handles. Most slots in the MTK implementation are the base defaults
  (`ret`, `return 0`, `return -1`, `return 1`, empty 24-byte value).
- `adapter::FeatureSettingDec` (6): defaults plus `updateMeta`, `updateCustomFeature`,
  `updateAppModuleName`.

## Structures

Offsets come from the AIDL ↔ micam conversion functions in `libmicamera_aidl_utils.so` and
`libmicamera_aidl_device.so`, whose AIDL side has the known NDK layout.

- `micam::Stream` (168 bytes; AIDL 120): id@0, streamType@4, width@8, height@12, format@16,
  usage@24 (i64), bufferSize@32, dataSpace@36, rotation@40, physicalCameraId@44 (int, `stoi` of
  the AIDL string), groupId@48, sensorPixelModesUsed@56 (vector<int>), dynamicRangeProfile@80,
  useCase@88 (i64), colorSpace@96, owner@100 (`micam::StreamOwner`, set by the core's
  `StreamWraper`, which embeds the Stream at +24). 104..167 are POD (zero them); the only
  non-POD member is the `sensorPixelModesUsed` vector.
- `micam::StreamConfiguration`: streams@0 (vector<Stream>), operationMode@24,
  sessionParams@32 (`shared_ptr<MiMetadata>`), streamConfigCounter@48,
  multiResolutionInputImage@52 (bool).
- `micam::HalStream` (40 bytes; AIDL 64): id@0, overrideFormat@4, producerUsage@8 (i64),
  consumerUsage@16 (i64), maxBuffers@24, overrideDataSpace@28, physicalCameraId@32 (int),
  supportOffline@36 (bool). `micam::HalStreamConfiguration` starts with vector<HalStream>@0.
- `micam::StreamBuffer` (88 bytes): streamId@0, buffer@8 (`const native_handle*`, from the
  buffer cache), bufferId@48 (u64), status@56, acquireFence@60 (fd, -1 if none),
  releaseFence@68 (fd, -1 if none); 16..47 are two `shared_ptr`s (ptr@16/ctrl@24,
  ptr@32/ctrl@40) filled by the core, @64 and 72..87 are POD (zero them).
- `micam::StreamBufferRet`: streamId@0, error/status@8 (0 when buffers are present),
  `vector<StreamBuffer>`@16 (AIDL union tag 1 = buffers).
- `micam::VendorTagSection` (48 bytes): sectionName `std::string`@0, `vector<VendorTag>`@24;
  `VendorTag` (40 bytes): tagId (u32)@0, tagName `std::string`@8, type@32.
- `micam::CameraResourceCost`: resourceCost (int)@0, conflictingDevices `vector<int>`@8;
  `getResourceCost` returns an int status.
- Not needed by us (return an error/false): `CameraOfflineSessionInfo`/`switchToOffline` and
  `CameraIdAndStreamCombination` (concurrent streams).
- `micam::CaptureRequest` (168 bytes; AIDL 264): frameNumber@0, inputBuffer@8 (StreamBuffer),
  outputBuffers@96 (vector<StreamBuffer>), settings@120 (`shared_ptr<MiMetadata>`),
  physicalCameraSettings@136 (vector of 24-byte `{int id; shared_ptr<MiMetadata> settings}`),
  inputWidth@160, inputHeight@164.
- `micam::BufferCache` (16 bytes): streamId@0, bufferId@8.
- `micam::CaptureResult` (168 bytes; AIDL 264): frameNumber@0, outputBuffers@8
  (vector<StreamBuffer>), inputBuffer@32 (StreamBuffer), partialResult@120,
  result@128 (`shared_ptr<MiMetadata>`), physicalCameraMetadata@144 (vector of 24-byte
  `{int id; shared_ptr<MiMetadata> metadata}`).
- `micam::NotifyMsg` (32 bytes): type@0 (1 = error, 2 = shutter), payload@8.
  ShutterMsg: frameNumber@0, timestamp@8 (i64), readoutTimestamp@16 (i64).
  ErrorMsg: frameNumber@0, errorStreamId@4, errorCode@16 (1..4).
- `micam::BufferRequest` (8 bytes): streamId@0, numBuffersRequested@4.
- `micam::BufferRequestStatus`: int enum, same values as AIDL.
- `micam::BufferParam` (read by `CustomizationIntf::createImageBuffer`): format@0 (Android HAL
  pixel formats, e.g. RAW10 0x25, RAW16 0x20, Y8 0x20203859, plus vendor values), width@4,
  height@8, usage@16 (u64), name@24 (`std::string`). Our `IImageBuffer` can allocate with
  `AHardwareBuffer` and lock for the plane addresses.

Disassembly of the conversion functions: `out/analysis/micam-adapter/asm/`.

Every structure the adapter fills or reads is now decoded (`PhysicalCameraMetadata` is the
24-byte `{int id; shared_ptr<MiMetadata>}` element above).

## PlatformInfoHolder return conventions

The MTK implementation leaves most of the 80 slots at base defaults: `ret`, `return 0`,
`return -1`, `return 1` and an empty 24-byte value returned by sret. Slots that return by sret
(index in the vtable listing) and must hand back a valid empty object, not garbage:

| Slot | Method | Returned object |
|------|--------|-----------------|
| 21 | `getFaceData` | large struct, zero at least 96 bytes |
| 23, 24 | `getAccData`, `getGyroData` | `std::vector` (24 bytes) |
| 25..28 | (base defaults) | `std::vector` (24 bytes) |
| 29, 30 | `getOISData`, `getAFData` | `std::vector` (24 bytes) |
| 31 | `getSensorId2RoleIdMap` | `std::unordered_map` (40 bytes) |
| 61 | `getSeamlessSwitchSupported(vector<int>)` | `std::map`/`set` (24 bytes; empty = begin node is the end node) |
| 78 | `getSpecificAsdInfo` | object by value |

`enableSensor`/`disableSensor` return `bool`; `createFDInstance` and `addAsdInfo` are tail calls.
Every other non-sret slot is safe returning 0.

## Algorithm engine plugins

`libmialgoengine` (`mialgo2::MPluginModule::loadPluginProvider`) `dlopen`s every
`com.xiaomi.plugin.*.so` under `/odm/lib64/camera/plugins/{common,streaming,...}` and
`/vendor/lib64/camera/plugins`, then calls:

- `extern "C" int miviconnect(mialgo2::ProviderManager*)`: allocates the plugin's provider
  (8 bytes, vptr only), calls `mialgo2::ProviderManager::add(provider)` and returns 1.
- Provider vtable (`PluginWraperProvider`, base `mialgo2::Provider`): dtor×2, the plugin version
  (`int` read from a global), the plugin name (`std::string` by sret, the `NodeName` used in the
  graphs), `create()` (`new` plugin object, zeroed with `memset`, constructor), and a second
  `std::string` by sret (description).
- Plugin base (`PluginWraper`, header-only, so the defaults live in each plugin). Rodin slot
  order, from the union of the overrides in the 50 rodin plugins (dumps in
  `out/analysis/micam-adapter/plugins/*.vt`; listing index, offset-to-top and typeinfo first):

  | Slot | Method | Base default |
  |------|--------|--------------|
  | 2 | `initialize(CreateInfo*, MiaNodeInterface)` | — |
  | 3 | `preProcess(PreProcessInfo)` | returns 0 |
  | 4 | `needPreProcess(MiaParams)` | non-trivial |
  | 5 | `processRequest(ProcessRequestInfo*)` | — |
  | 6 | `processRequest(ProcessRequestInfoV2*)` | — |
  | 7, 8 | unknown (4 arguments) | write `false` to the 4th (`bool*`) |
  | 9 | `customizeOutBufferFormats(map<int,MiaFrameInfo>&, const map&, const map&, const customizeOutExtend&)` | `ret` |
  | 10 | `postProcess()` | returns 0 |
  | 11 | `flushRequest(FlushRequestInfo*)` | — |
  | 12 | `destroy()` | — |
  | 13 | `isEnabled(MiaParams)` | — |
  | 14 | `reset()` | `ret` |
  | 15, 16 | unknown | return -1 |
  | 17, 18 | destructors | — |
  | 19 | unknown (copies fields of arg1 into arg2) | — |
  | 20 | `isPreProcessed()` | returns 0 |
  | 21 | `supportPreProcess()` | returns 0 |

  Derived classes add their own virtuals after slot 21 (e.g. `processResultDone(CallbackInfos&)`
  in the MTK `hw*` plugins, which also inherit a callback interface: second vtable after
  offset-to-top −8). nezha's base has two extra slots (`onPrepareRequest`, `onProcessDestroy`),
  so plugins are not binary-compatible across the two ROMs: take every plugin from rodin.
  Slot 19 (rodin) is the inline `ImageParams` → `MiImageBuffer` conversion every plugin carries.
- `MiaNodeInterface` (88 bytes, passed by value; built in `mialgo2::MiaNode::init`): the owner
  node `void*`@0, then function pointers taking the owner first: `setOutputFormat(void*,
  MiaFrameInfo)`@8, `setResultBuffer(void*, uint32_t)`@16, `releaseableUnneedBuffer(void*, int,
  int, PluginReleaseBuffer)`@24, `releaseOutbufferAndTryNotifyNextNode(void*, int)`@32,
  `setMessageToMihal(void*, MiaResultCbType, MiaResultCbInfo&)`@40,
  `setMetainfoToMihal(void*, const char*)`@48, `requestOutputBuffer(void*, uint32_t, uint32_t,
  void*)`@56, `preRequestOutputBuffer(void*, uint32_t, uint32_t)`@64,
  `getTuningBufForPrivMeta(void*, uint32_t, long, void*)`@72,
  `updateMiaImageRefCount(void*, uint8_t*, bool)`@80. Plugins copy it whole.
- `ProcessRequestInfo`: input buffers `std::map<uint32_t port, std::vector<ImageParams>>`@0,
  output buffers (same type)@24 (in the map node, the value vector is at node+40), then
  request data (frame number, metadata) not decoded yet.
- `CreateInfo`: nodeInstance `std::string`@8, a byte@48, frameworkCameraId@60,
  operationMode@64, session metadata `shared_ptr<MiMetadata>`@72/80, init width@92,
  height@96, more sizes (preview/video) at 104/108, 116/120, 152..172, 180 and 216,
  roleId@220. The memcpy template ignores it.
- `ImageParams` (from the inline conversion): format@0, width@4, height@8, @24 (copied to
  `MiImageBuffer`+76), stride@40, scanline@44, logical metadata `shared_ptr<MiMetadata>`@48,
  physical metadata `shared_ptr<MiMetadata>`@64, numberOfPlanes@96, plane fds `int[]`@100,
  plane addresses `uint8_t*[]`@112. Size not yet known (≥ 136).
- `mialgo2::MiImageBuffer` (`libcom.xiaomi.pluginutils`): format@0, width@4, height@8,
  stride@12, scanline@16, numberOfPlanes@20, plane `uint8_t*[3]`@24, fd `int[]`@48, @76.
  `PluginUtils::miCopyBuffer(MiImageBuffer*, MiImageBuffer*)` and `dumpToFile` work on it.
- Template for our own plugins: rodin's `com.xiaomi.plugin.memcpy` (52 KB): `initialize` stores
  the `MiaNodeInterface` and ignores `CreateInfo`; `processRequest(ProcessRequestInfo*)` takes the
  first input and output `ImageParams`, converts both and calls `miCopyBuffer` when size and
  format match. A pass-through `hwhalproc`/`hwproc` is that plugin with another name.
- Still unknown: the total size of `ImageParams`, part of `CreateInfo`, the tail of
  `ProcessRequestInfo`, `ProcessRequestInfoV2`,
  `FlushRequestInfo`, `PreProcessInfo`, `MiaParams`, `MiaFrameInfo`. The portable rodin plugins
  do not need them from us (they keep their own build).

## Platform plugins

The mode graphs (below) use four plugins that do not port:

| Plugin | Graphs | Role in the MTK graphs | Inputs → outputs |
|--------|--------|------------------------|------------------|
| `hwhalproc` | 79 | streaming ISP pass: EIS warp (`WPEWARPPQ*`), MCNR (`VSEMCNR*`), PQ | NV12/NV21/P010/RAW10/Y8 → NV12/NV21 to preview, video and `hwjpeg` |
| `hwproc` | 77 | capture ISP reprocess: `Raw2Yuv*`, `Raw2Raw*` (AINR, SN), `Mfnr*`, `Bss*`, `Yuv2Yuv[Scale]*`, `Rgb16/32→Yuv` | RAW10/RAW16/P010/NV21/RGB → P010 (gain map), NV21/NV12, RAW16 |
| `hwjpeg` | 48 | JPEG encoder | NV12/NV21 → BLOB (to `jpegrAggr`, `heifedit`, sinks) |
| `hwstream` | — | streaming RAW path | RAW16 |

They are thin wrappers: all four import only
`hwadapter::mipostprocinterface::MiPluginAdaptor::{create, process(ProcessInfos&, ProcessRequestInfo[V2]*), flush, destroy, addVideoMovieEffect}`
from `libcom.xiaomi.hwadapter.postprocinterface.so`, which drives the MTK post-processing
provider (`libmtkcam_postprocprovider`, `NSCam::IMetadata`, `mcam::` streams;
`MiCaptureEngine`, `MiStreamEngine`, `MiBssEngine`, `MiPostProcDevice`) and
`libcom.xiaomi.hwadapter.decoupleutil.so` (MTK image buffer heaps and metadata conversion).
Replacing them means writing our own `hwhalproc`, `hwproc` and `hwjpeg` plugins (same node
names, so the graphs need no rename), or graphs that do not use them.

What the S20+ offers for them (Samsung HAL `media.camera` dump of 02/12,
`out/logs/camera-miui-20261202/`): camera 0 (wide) has `PRIVATE_REPROCESSING` and `RAW`, camera 2
(ultra-wide) has `RAW`; no camera has `YUV_REPROCESSING`. There is no RAW → YUV reprocess
through the ISP, so the MTK `Raw2Yuv` graph nodes cannot be mapped onto the Samsung HAL. The
LineageOS vendor has the Exynos `libhwjpeg.so` (`ExynosJpegEncoder`, `/dev/video12` m2m JPEG)
and `libacryl.so`/`libexynosscaler.so` (G2D/MSCL scaling and color conversion), and rodin has the
portable `swjpegencode` (libyuv + software JPEG). So:

- `hwjpeg` → `ExynosJpegEncoder`, or `swjpegencode` in the graphs.
- `hwproc` `Yuv2Yuv[Scale]` → `libacryl`; `Raw2Yuv`/`Raw2Raw`/`Mfnr`/`Bss` have no Exynos
  equivalent (a CPU/GPU RAW pipeline would be a project of its own).
- `hwhalproc` → pass-through copy (EIS and MCNR stay in the Samsung HAL).

## Configuration

Paths the framework reads:

- `/odm/etc/camera/xiaomi/`: the mode graphs (`*.json`, one per pipeline), `mivisettings.json`
  (`"Soc": "MTK"`, engine thread counts, log level), `mivivendorstreamconfig.json`,
  `mivistreamformat.json`, `miviphotographerconfig.json`, `overridesettings.json`,
  `satsettings.json`, the `Eco*.json` and filter LUT PNGs. These files carry `//` and `/* */`
  comments; `out/analysis/micam-adapter/json/` has stripped copies.
- `/odm/etc/camera/miSATTRatio_params_{2,3}sat[_video].json`, `com.xiaomi.dcal.*.golden`
  (dual-camera calibration), `camxoverridesettings.txt`.
- `/odm/lib64/camera/plugins`, `/odm/lib64/camera/zsl`, `/vendor/lib64/camera/plugins`,
  `/vendor/lib64/libmiSATTranslate.so`, `/data/vendor/camera/`.

`mivivendorstreamconfig.json` lists, per app mode (`Signature`: `RearSat`, `Single`,
`SingleFront`, `DualBokeh`, `SuperHD`, `RearSuperNight`, `Professional`, the video modes...), the
role IDs, the vendor and mialgo operation modes, a feature mask and the HAL streams to configure
(role, format, usage, data space, ZSL). rodin asks for MTK private formats (`0x2201` "bayer10",
`0x1000`, `0x201e`, `0x2504`) plus RAW16 (32), NV21 (17), Y8 and P010 (54).
`mivistreamformat.json` maps each photographer type (`Photographer_SIMPLE` 0, `HDR` 1, `SR` 2,
`SN` 3... 35 types) to the input formats per role.

The core converts only four private formats (`mihal::PostProcessor::convertFormat`:
`0x2201` → RAW10, `0x2019` → `0x40000000`, `0x2203` → `0x40000002`, `0x2329` → `0x40000007`) and
passes every other format through, so stream configurations with standard Android formats work
unchanged. The S20+ needs its own `mivivendorstreamconfig.json`, `mivistreamformat.json` and
graphs, written for YUV (`YCbCr_420_888`/NV21) from the Samsung ISP.

Mode graphs: each file has `NodesList.Node[]` (`NodeName` = plugin name, `NodeInstance`,
`NodeProperty[]`) and `PortLinkages.Link[]` (`SrcPort`/`DstPort` with `NodeInstance`, `PortId`,
`PortFormat`; `SourceBuffer*`/`SinkBuffer*` are the session's streams). Extracted tables:
`out/analysis/micam-adapter/node-usage.txt` (plugin use count), `mode-graphs.txt` (plugins per
graph, non-portable ones marked) and `graph-links.tsv` (every link with formats). Input formats
of the portable plugins: RAW16 only for `arcrawhdr`, `arcsoftsr`, `rawsuperlight_turbofusion[_front]`,
`sranchor`, `rawhdranchor` and `jgvideonight`; YUV/Y8 for `misat`, `ldc`, `skinbeautifier`,
`filter`, `watermarkV2`, `mihisv2/3`, `movieeffect[neon]`, `capbokeh`, `capdepth`,
`facebeautypreview`, `portraitrepair`, `depurple`. The RAW plugins work only with a RAW → YUV
step after them, which the S20+ does not have (see above); the first graphs should be YUV-only.
Graphs reference plugins absent from rodin (`facealignpreview`, `mialgoainr`, `miellc`,
`jiganvideobokeh`, `remosaic`, `mibokeh`, `miaihdr`, `dc`, `caphdr`, `aiasd`,
`com.qcom.plugin.gpu`): leftovers, not used by rodin's modes.

## Vendor tags

The MTK vendor tag table is built in code (`getCustomGlobalSections()`/`getCustomTagInfo()` in
`vendor/lib64/mt6899/libmtkcam_custom.metadata.so`, ~314 tags); we do not copy it. Our adapter
declares its own table, extending the format of `modules/exynos990/camera/hyos_camera.conf`
(`tag name type`, `set id name value`):

- App-facing names and types from the MiuiCamera smali
  (`modules/exynos990/micam_adapter/tools/app_tag_types.pl`): 840 keys (450 int32, 327 byte,
  49 float, 14 int64); 331 of them are static characteristics the app reads.
  `out/analysis/micam-adapter/tags/app-tags.tsv`, `app-static.txt`.
- Names used inside the framework and plugins (strings): 326 framework, 227 plugins, 465 in
  total (`tags/framework.tsv`, `plugins.tsv`, `mivi-names.txt`); 205 are not declared by the app.
  Their types are learned from the `type` argument the callers pass to `update()`.
- Only 31 of the app's static keys are named in the MIVI libraries and 111 match the MTK custom
  metadata by last name component (`tags/mtk-custom-strings.txt`): the static values (lens roles,
  SAT ranges, feature switches) are ours to fill, per camera.

## How the framework works

Source layout, from the paths left in the binaries (`out/analysis/micam-adapter/source-paths.tsv`):
`vendor/xiaomi/proprietary/mivifwk/` with `hal/micam-service` (AIDL provider/device/session,
`EcoEngine`, FPS checker), `hal/micam-core` (`libmicamera_hal_core`), `hal/micam-policy`
(`libmicamera_hal_policy`, MTK flavour in `micam-policy/mtk`), `hal/misensor-policy`
(`libcom.xiaomi.sensorpolicy`, SAT/bokeh lens decisions), `hal/bgservice`, `hal/adapter/mtk`
(the MTK `libmicamera_adapter`), `mialgoengine`, `external/common/*` (metadata, plugin and debug
utilities), `external/vendor/algoengine-custom/mtk` (`libmialgoengine_custom`),
`external/odm/plugins/{general,mtk}` and `external/odm/policy/zsl/mtk` (ZSL selectors in
`/odm/lib64/camera/zsl/com.xiaomi.zsl.{default,dsac,hdr}.so`), `plugins/mtk/hw*`.

Start-up (`mihal::CameraManager::initialize`):

1. `getAdapterProviderInstance()`, then `getCameraIdList` and, for every adapter camera,
   `getDeviceInterface` + `getCameraCharacteristics`.
2. Each camera's `com.xiaomi.cameraid.role.cameraId` is read (the Xiaomi role: 0 rear wide,
   1 front, 20 tele, 21 ultra-wide, 22 macro, 60+ logical/SAT, 61/63 bokeh, 64 third-party...; numbering
   from the app's `Camera2CompatAdapterRole`, which reads the same key),
   `updateStaticInfo` checks `xiaomi.capabilities.MiviVersion`,
   `com.xiaomi.ext.capabilities.watermark.version` and `...filter.version` and counts the session
   and request keys, the metadata goes into `StaticMetadataWraper`, and a `mihal::VendorCamera`
   is created; `updataMergedStaticInfo` merges the static info of all vendor cameras.
3. Unless it is a VTS run, two `mihal::MockCamera`s are added with the next two IDs after the
   vendor cameras (virtual cameras used for offline/"darkroom" processing requests).
4. `persist.vendor.cameraid.totalnum` is set to the camera count.

Platform selection: `CameraManager::isQCOMPlatform/isMTKPlatform/isXRINGPlatform` read
`midebug::MiaInternalProp` setting 7, which comes from `"Soc"` in
`/odm/etc/camera/xiaomi/mivisettings.json` (0 QCOM, 1 MTK, 2 XRING). The MTK branches are taken in
`StreamWraper`, `VendorCameraSession::createSession`, `MockCamera::initStaticInfo` and the policy
(`getPhotographerType`, `buildDarkroomConfigOverride`, `buildStreamingDarkroomConfigOverride`,
`initSrCapabilities`...); the policy library itself carries the MTK implementation
(`DeviceSessionPolicy_Mtk`, MTK photographers). Keep `"Soc": "MTK"`: it is the only branch
these binaries were built and tested with.

Session (`mihal::Session`, `mihal::CameraMode`):

- `configureStreams` from the app carries an operation mode (the Xiaomi app modes, e.g.
  `0x8001` SAT, `0x8005` single, `0x800a` super night, `0x8004` video, `0x9xxx` algo modes) and
  session parameters (`com.xiaomi.sessionparams.*`). `policy::DeviceSessionPolicy` looks the mode
  and role up in `mivivendorstreamconfig.json` and builds three configurations:
  `buildConfigToVendor` (the internal HAL streams and the vendor operation mode, sent to the
  adapter session), `buildConfigToDarkroom` (the snapshot graph for `libmialgoengine`) and
  `buildConfigToStreamingDarkroom` (the realtime preview/video graph).
- So the adapter session sees the **vendor** operation mode (`VendorOpMode`, e.g. `0x9002`; inferred
  from the JSON field names and `buildConfigToVendor`, to confirm on the device) and the internal
  streams, not the app's streams; it must map them onto the Samsung HAL (normal or
  constrained high speed).

Requests and results:

- Preview/video requests go through `mihal::Previewer` and `RealtimePostProcessor` (streaming
  graph: `mihisv2/3` EIS, `misat`, beauty, filters, `hwhalproc`) or straight back to the app.
- Snapshot requests create a `mihal::Photographer` (types in `mivistreamformat.json`: simple,
  HDR, SR, SN, burst, fusion, MFNR, bokeh, manual, RAW...). The photographer picks frames from the
  ZSL queue (`ZSLProcessor`, selectors in `/odm/lib64/camera/zsl/`) or sends its own vendor
  requests (`RequestExecutor`), and hands the frames to `PostProcessor`, which runs a
  `mialgo2::MiaOfflineSession` with the snapshot graph; the JPEG/HEIC goes to the app stream.
- `SortResult` reorders vendor results; `notify` and partial results are forwarded.
- DSAC (`DirectStorageAccessController`, `DSACSettings.json`): when memory, thermal or storage
  limits are hit, pending snapshots and their metadata are stored under `/data/vendor/camera/`
  and processed later; `AppSnapshotController` and `IBGService` serve the background processing
  results to the app/Gallery.
- Results the policy reads from the vendor (beyond the AOSP keys): `xiaomi.ai.asd.*`,
  `xiaomi.ai.misd.*` (scene detection), `xiaomi.thermal.*`, `xiaomi.insensorzoom.status`,
  `xiaomi.remosaic.detected`, `xiaomi.specshot.mode.detected`, `xiaomi.sat.*`,
  `xiaomi.capturefusion.*`, `com.xiaomi.satfallback.switchStatus`, `xiaomi.mfnr.enabled`,
  `xiaomi.superResolution.enabled`... Missing keys mean "feature off", not an error; the full
  table is `out/analysis/micam-adapter/tag-users.tsv`.

## What the HAL needs

Libraries (`out/analysis/micam-adapter/stack-closure.tsv`, walked from the provider, policy,
engine and utility libraries, stopping at the adapter): 60 rodin vendor libraries that the
S20+ does not have (ship them), 37 already in the LineageOS vendor, 5 in the HyperOS
`system_ext`. Two of them are platform libraries we write (`libmicamera_adapter.so`,
`libmialgoengine_custom.so`); the only other MTK reach is `libmtkcam_imgbuf_v2` (and its
`libion_mtk`, `libgralloc_extra`, `libged`... chain), needed only by the MTK
`libmialgoengine_custom` and `postprocinterface`, so it disappears with our own versions.
`libOpenCL.so` (for `libmiSATTranslate.so` and `sranchor`) exists in the LineageOS vendor as a link
to the Mali driver; EGL/GLES are used by the beauty, filter and watermark plugins.

Binder services:

- Registers: `ICameraProvider/internal/0` (our `main`) and, from inside
  `libmicamera_hal_core` (`BgServiceIntf`), `vendor.xiaomi.hardware.aidlbgservice.IBGService/default`
  (needs its VINTF entry and SELinux `add`).
- Optional: `vendor.xiaomi.hardware.camera.synthetic.IVirtualCameraRegistrar/default`
  (`vendor.xiaomi.hardware.dynamiccameraserver`, virtual/injected cameras); the provider
  works without it (`AServiceManager_isDeclared`/`checkService`).
- `libcameraopt.so` registers `vendor.xiaomi.hardware.quickcamera.IQuickCameraService/default`
  (quick launch) and reads `/odm/etc/camera/cameraopt*.json`; not in the minimum set.

Files and directories:

- Read: `/odm/etc/camera/xiaomi/*` (settings, stream configs, graphs, `DSACSettings.json`,
  `EcoInfo*.json`, `ecoenginevendorstreamconfig.json`, `aispsensormodesettings*.json`),
  `/odm/etc/camera/miSATTRatio_params_*.json`, `com.xiaomi.dcal.*.golden`,
  `/odm/etc/camera/camxoverridesettings.txt`, filter LUT PNGs, plugins and ZSL selectors in
  `/odm/lib64/camera/`. The `%s` in names such as `%smivivendorstreamconfig%s.json` are a directory
  prefix and a variant suffix (`_8g` for 8 GB RAM variants).
- Written: `/data/vendor/camera/` (`offlinelog/`, `capturesnap`, DSAC storage, dumps,
  `mivimeminfo.txt`).

Properties: 643 names in the stack (`out/analysis/micam-adapter/props.tsv`), almost all
`persist.vendor.camera.*`/`vendor.debug.*` tuning and debug switches with defaults in code. Read
from the build: `ro.product.{device,board,model,manufacturer,name}`, `ro.build.product`,
`ro.miui.region`, `ro.boot.hwc` and `ro.boot.camera.config` (some plugins choose sensor variants
with them), `ro.vendor.dynamiccamera.ability_level`. Written: `persist.vendor.cameraid.totalnum`.

SELinux (read from the rodin policy): `camerahalserver` runs as `mtk_hal_camera`, which gets
`gpu_device` and the DMA-BUF heaps. `IBGService/default` is labelled
`hal_aidlbgservice_service`; `platform_app`, `priv_app` and `system_app` (camera app and
Gallery) get `find`, binder call/transfer and `fd use` on `hal_aidlbgservice`.
`IVirtualCameraRegistrar` is `hal_dynamic_camera_service`. `/data/vendor/camera` is the generic
`vendor_data_file` (rc: `mkdir /data/vendor/camera/offlinelog 0777 cameraserver audio`). On the
S20+ the service runs in the LineageOS `hal_camera_default` domain plus these rules, the `/odm`
camera configs and plugins, Mali GPU access (OpenCL/GLES plugins) and the camera properties;
the rest comes from denials on the device.

## Adapter contract

What the core needs from `libmicamera_adapter` beyond the interfaces above:

- Static characteristics per camera: the Samsung keys plus
  `com.xiaomi.cameraid.role.cameraId` (required), `xiaomi.capabilities.MiviVersion`,
  `xiaomi.capabilities.quick_view_mask`, `xiaomi.scaler.availableStreamConfigurations` and
  `com.xiaomi.scaler.availableStreamConfigurations`,
  `xiaomi.scaler.availableSuperResolutionStreamConfigurations`,
  `xiaomi.scaler.availableLimitStreamConfigurations`, `xiaomi.sensor.info.activeArraySize`,
  `xiaomi.superResolution.{isSrZSLSupported,isHdsrZSLSupported,zoomRatioThresholdToStartSr}`,
  `com.xiaomi.camera.supportedfeatures.{fovCrop,QuickShotDelayTimeMask}`,
  `com.xiaomi.aishutter.supported`, `org.quic.camera.jpegdebugdata.size`, and the static keys
  the app reads (`tags/app-static.txt`).
- `getVendorTags`: every `xiaomi.*`/`com.xiaomi.*` name the framework, plugins and app use
  (section "Vendor tags"), with their types. The core declares some sections itself
  (`mihal::getExtendGlobalSections`, code at 0x1f5fa0 of `libmicamera_hal_core`, reached through
  a veneer), so the adapter must not repeat them: `com.xiaomi.ext.capabilities`
  (`watermark.version`, `filter.version`) and `com.xiaomi.ext.control`/`com.xiaomi.control`
  (`display.enable`, `policy.masterId`, `policy.sensorMode`, `frameskip.enable`,
  `reconfig.firstFrameNumber`, `firstFrame.quickview.enable`,
  `streetmode.anchor.{timestamp,framenum,order}`, `specialApp.type`,
  `moveBufferSize.{first,second}`, `qcfa.isSuperRemosaic`).
- `configureStreams` receives the vendor operation mode and internal streams (standard formats in
  our stream configuration JSON); `processCaptureRequest` receives internal requests with buffers
  from the core (the core implements HAL buffer management towards the app; the adapter can stay
  on request-provided buffers).
- Results: AOSP result keys, partial results, shutter `notify`, and the optional `xiaomi.*`
  result keys above.

## Engine customization library

`libmicamera_hal_core`/`libmialgoengine` `dlopen` `libmialgoengine_custom.so` and call
`extern "C" GetInstance()`, which returns a `mialgo2::CustomizationManagerImpl`
(vtable: dtor×2, `Init()`, `GetPrunerCustomization()`, `GetSessionCustomization()`,
`CreatePlatformBufferAllocator(const std::string&)` → `shared_ptr`). The MTK implementation:

- `MtkPrunerCustomization` (graph pruning per request: `disablePortSelect`,
  `lookForDisableNodesForPreAnchorProc`, `nodeBypassRuleSelect`, `customizedForBokeh`,
  `customizeFinal`, `customizeForUltraHdr`): the Exynos version can return "no change".
- `MtkSessionCustomization` (`prepareForExifUpdate`, `updateExifInfo`, `getFaceExifInfo`): EXIF
  extras; can be empty.
- `MtkPlatformBufferAllocator` (`allocateGrallocBuffer(format, w, h, usage, const native_handle*&,
  stride&, name, void*& priv)`, `allocateIonBuffer(format, w, h, uint8_t*& va, size&, int& fd,
  name, void*& priv)`, `releaseBuffer(priv)`, `isFormatSupport(format)`, plus a non-virtual
  `convertFormat`): the engine's intermediate buffers. Ours: gralloc through `AHardwareBuffer`
  and the second call through DMA-BUF heaps (`libdmabufheap`).

Ours (`modules/exynos990/micam_adapter/custom/engine_custom.cpp`, built by
`scripts/micam_adapter_build.sh`, exports only `GetInstance`, 05/12/2026): the vtables of
rodin's binary (manager 6 slots; pruner 9: dtor x2, `disablePortSelect`,
`lookForDisableNodesForPreAnchorProc`, `nodeBypassRuleSelect` returning 0, `customizedForBokeh`,
`customizeFinal`, slot 7 returning an empty 24-byte object through x8, slot 8; session 6, slot
5 returning true). Every pruning hook leaves the graph unchanged. `CreatePlatformBufferAllocator`
returns an empty `shared_ptr` for now: the engine allocates its buffers itself (the MTK
allocator's `isFormatSupport` returns false unless a debug property is set).

## Implementation

Source in `modules/exynos990/micam_adapter/`, build in `scripts/micam_adapter_build.sh` with
`configs/micam-adapter/CMakeLists.txt`. Output goes to `out/micam-adapter/<device>/current`
with `ORIGIN`, `NOTICE`, `BUILD-INPUTS` and `SHA256SUMS`.

- `include/micam_adapter/abi.h` holds the whole ABI. It covers the global `MiMetadata`,
  `MiEntry`, `Content` and `OwnerShip` types. It covers `adapter::MetaImplBase` (20 virtual
  methods) and every `micam::` structure, enum and interface listed above. It also covers
  `adapter::PlatformInfoHolder` (80 slots, with the MTK default bodies), `CustomizationIntf`,
  `FeatureSettingDec` and `AdapterManager`.
- `src/abi_check.cpp` asserts every offset and size at compile time with the NDK compiler.
  bionic's `std::shared_mutex` is 140 bytes with 4-byte alignment, so the `MetaImplBase`
  mutex sits at 24, the base is 168 bytes and derived data starts at 168. `std::function` is
  48 bytes.
- `tests/vtable_slots.cpp` is a host test (g++, Itanium ABI, same layout as AArch64). It checks
  the virtual slot of every method against the rodin vtable listings.
- Build flags: NDK r25c clang (API 33) with `-D_LIBCPP_ABI_NAMESPACE=__1 -nostdlib++`,
  linked to the port vendor `libc++.so`. Also `-fno-rtti` (the MTK adapter vtables carry no
  typeinfo), `-fno-exceptions` and hidden visibility.
- The audit runs after the build. It requires ARM64, no RPATH, no `libc++_shared` and the right
  SONAME. The exports must be exactly `GetInstance` and `_Z26getAdapterProviderInstancev`.
  Every undefined symbol must resolve in the link inputs or the NDK libc/libm/libdl stubs.
- Metadata (`src/metadata.cpp`): `hyos::micam::Metadata` keeps an AOSP `camera_metadata`.
  `update` checks the tag type and grows the buffer when it is full. `remove` returns
  `-ENOENT` for a missing tag. `find` returns an empty entry (type `NUM_TYPES`) when the tag
  is absent. `toAndroidMetaRelease` hands over a clone.
  - `createMetadata` with `OWNERSHIP_TAKE` adopts the buffer it is given; with `KEEP` it clones
    the buffer.
- Vendor tags (`src/tags.cpp`): the core hands the merged sections, its own included, to
  `IMicamProvider::overrideVendorTagSection`. The adapter builds a table that is never freed
  and installs it with `set_camera_metadata_vendor_ops`. That function lives in AOSP's
  `camera_metadata_hidden.h`, so the adapter declares it itself.
  - The core's own ids are `0xF000000x`. Ids below `0x80000000` and duplicates are skipped.
    The tags we add in step 3 must avoid the core range.
  - Since 08/12/2026, MediaTek ids the RAW plugins read by number keep fixed ids
    (`tag ... <id>`, `reserve <id>`), and the numbered Xiaomi sections skip their sections.
    `result`/`derive` statements add frame values. See `docs/micam-raw-plugins.md`.
  - `convertNameToId` resolves AOSP names (section tables) and the installed vendor names.
- `src/adapter.cpp` holds the customization, the platform information holder and the entry
  points.
  - `PlatformInfoHolder` keeps the MTK defaults, and `getFaceData` returns zeroed data.
  - `createImageBuffer` returns null with a warning (step 5).
- `src/provider.cpp` is the provider (step 3). Its start-up follows the AOSP legacy camera
  provider:
  - `dlopen` the Samsung module (`camera.exynos990.so`), then `init()` (module API 2.4+).
  - Install the vendor tags. The Samsung sections keep their ids. The Xiaomi sections from the
    configuration get the section numbers after the Samsung ones, one per prefix up to the
    last dot, always below the core's `0xF000`. A Xiaomi name already in the Samsung table is
    skipped.
  - Call `set_callbacks`, `get_number_of_cameras` and `get_camera_info` for each configured
    camera. The adapter ids are the Samsung ids.
  - Characteristics are a clone of the Samsung ones plus the `copy` and `set` values and the
    role keys (`role.cameraId`, `role.cameraIds`). The added keys are appended to
    `availableCharacteristicsKeys`. `getCameraCharacteristics` returns a fresh
    `MiMetadata(shared_ptr<MetaImplBase>)` each time. The constructor and destructor come from
    the rodin `libcom.xiaomi.metadatautils`, now a link input.
  - `getResourceCost` returns the Samsung `resource_cost` and conflicting devices.
  - `setTorchMode` forwards to `set_torch_mode`, mapping errors as AOSP does. Torch strength is
    not supported.
  - `getPhysicalCameraCharacteristics` uses `get_physical_camera_info` (API 2.5+).
  - `notifyDeviceStateChange` forwards to the module.
  - The module's status callbacks go to the framework's `IMicamProviderCallback`. Its three
    methods were read from the `AidlCameraProvider` vtable: `cameraDeviceStatusChange(int,
    CameraDeviceStatus)`, `torchModeStatusChange(int, TorchModeStatus)` and
    `physicalCameraDeviceStatusChange(int, int, CameraDeviceStatus)`. They return void and use
    the AIDL values, which are the camera3 ones.
  - `open` and `isStreamCombinationSupported` return `OPERATION_NOT_SUPPORTED` until step 4.
  - Without a usable module the provider lists no camera (the step 2 behaviour).
- `hyos_micam.conf` (`/vendor/etc`, syntax in `src/config.h`) configures the provider.
  - It sets the module, the cameras with their roles (0 wide → 0, 1 front → 1, 2 ultra-wide
    → 21; tele 52 waits for step 6), `tag` declarations, and `set`/`copy` values.
  - It declares 457 Xiaomi tags: the `xiaomi.*`/`com.xiaomi.*` request and result keys of the
    app with their Java types, its static keys only when a value is set (see "Device results"), plus `xiaomi.capabilities.MiviVersion` (float, written by the core),
    `quick_view_mask`, `xiaomi.scaler.availableStreamConfigurations` and
    `xiaomi.sensor.info.activeArraySize`. The core-declared tags are left out.
  - It copies `android.scaler.availableStreamConfigurations` to both Xiaomi scaler keys (read by
    the app and by the core's `getMaxYUVResolution` and `MockCamera::initStaticInfo`). It also
    copies the active array size.
  - The 205 framework-only names without a known type are not declared yet. They are learned in
    steps 4 and 5; `update` and `find` on them fail as "feature off".
- `tests/config_test.cpp` is a host test of the parser. It checks the shipped file and a
  synthetic one covering every statement and error. It found that `copy` lines named tags
  declared further down, so the parser now reads the tags first.
- `src/session.cpp` holds the sessions (step 4), over a Samsung camera3 device. It follows the
  AOSP HIDL camera3 session (`CameraDeviceSession` 3.2 to 3.5).
  - `open` opens the device (API 3.2 or later) and calls `initialize` with our callback
    operations.
  - `configureStreams` keeps one `camera3_stream_t` per stream id, so the HAL's `priv` stays
    with the stream across configurations. A reused id may not change its type, size or
    format.
    - The framework usage goes in as the consumer usage; the HAL usage comes back as the
      producer usage (consumer usage for input streams).
    - The V0 data spaces are mapped to the legacy values (AOSP `mapToLegacyDataspace`).
    - Xiaomi vendor operation modes (0x8000 and up) are sent as `NORMAL`.
    - A failed configuration keeps the previous streams.
  - Buffers: the framework hands raw handles. libmicamera_aidl_device only duplicates the
    fds into a new `native_handle`, and the MTK adapter imports them itself through its
    gralloc helper.
    - Ours imports them with the port vendor's libui `GraphicBufferMapper` (the
      singleton the core also uses; `importBufferNoValidate`/`freeBuffer`, bound by symbol
      name in `src/gralloc.cpp`).
    - Imports are cached per (stream id, buffer id) and freed on `cachesToRemove`, on stream
      removal and on close. Buffer id 0 is imported per request.
  - Fences:
    - The HAL gets a duplicate of each acquire fence (camera3 closes it).
    - HAL release fences are waited for (3 s at most) and closed.
    - The framework always gets -1, so fd ownership is never shared.
  - Results hand back the exact `StreamBuffer` the framework sent, the core's two
    `shared_ptr`s included, with the HAL status. Metadata is always a `MiMetadata` (empty
    when the HAL sends none), and physical camera metadata is passed on.
  - Notifications: shutter (readout timestamp = start of exposure) and errors, with the
    stream id found from the HAL stream pointer.
  - `isStreamCombinationSupported` uses the module's `is_stream_combination_supported` (API
    2.5). `signalStreamFlush` and `isReconfigurationRequired` are used only on device API
    3.6 or later; otherwise reconfiguration is always required. Offline sessions are
    refused.
  - HAL buffer management (3.6) is not offered; the Samsung HAL is 3.5.
- `tests/session_probe.cpp` (`hyos_micam_probe`, in the kit only) is a device test of the
  sessions without the MIVI core.
  - It opens a camera through our adapter and configures one YUV output (the listed size
    closest to 1280x720).
  - It allocates the HAL's `maxBuffers` with `AHardwareBuffer` and runs 60 requests, the
    settings only on the first one.
  - It checks shutters, results, buffer statuses and the frame rate, and writes the last frame
    as I420.
  - Options added on 08/12/2026 for the Samsung seamless zoom camera 20
    (`docs/camera-hyperos.md`):
    - `--preview 1`: an app-like preview stream;
    - `--zoom R`: `samsung.android.scaler.zoomRatio`, `android.control.zoomRatio` and a centered
      `android.scaler.cropRegion` (the whole array under 1x);
    - `--crop R`: the crop ratio apart from `--zoom`;
    - `--fps N`: `aeTargetFpsRange` [N, N].
  - It prints the exposure, ISO and AE state of the first results and the zoom-related
    characteristics.
- `params <id> <key=value;...>` in `hyos_micam.conf` (08/12/2026) is a CameraParameters string.
  After each successful `configure_streams`, the session hands it to the Samsung HAL
  `set_parameters` extension (`camera3_device_ops.reserved[0]`, `setParameters_vendor`). That call
  is what starts the HAL's UniPlugin loader thread, which camera 20 needs for its fusion plugins.
  The test kit has `params 20 shootingmode=0`; the repo conf has no `params` line yet.
  For such a camera the session also publishes the Samsung zoom ratio of each request
  (`samsung.android.scaler.zoomRatio`) through the exported `float hyos_micam_fusion_zoom()`,
  which our fusion plugin reads to crop past the ISP's 8x (`docs/camera-hyperos.md`, "Past 8x").
- `request <full.name>` (09/12/2026) lists a declared tag in `availableRequestKeys` and
  `availableResultKeys`; the HyperOS app turns a feature on only for listed keys.
- `night <id|*> <enter> <capture ms> [<frames> [<ev>...]]` (09/12/2026) stands in for the Xiaomi
  scene detector: from exposure ms × ISO / 100 ≥ `<enter>` (off below half) the frame results
  carry `xiaomi.ai.misd.NonSemanticScene` night, `SuperNightCaptureExpTime` and
  `xiaomi.supernight.checker` (burst of `<frames>`, 1..8, default 6, per-frame EVs). It drives the
  photo mode's auto super night (`docs/micam-raw-plugins.md`).
- `libmialgoengine_custom.so` `disablePortSelect` (09/12/2026) also cuts, in
  `FrontSingleSnapshot`, the RAW branch of a normal photo or the YUV branch of a super night
  burst, from `xiaomi.supernight.raw.enabled`; it logs each pipeline name once.
- `service/main.cpp` replaces rodin's `camerahalserver` main without the MTK services.
  - It names itself `camerahalserver`, sets a 16-thread binder pool and calls
    `micam::AidlCameraProviderIntf::CreateProvider(instance)`.
  - It registers `ICameraProvider/<instance>` (default `internal/0`).
  - `--no-register SECONDS` only creates the provider, waits, and exits. That mode is used for
    the load test and needs no VINTF entry.
- Builds: step 2 (`result.AFV9m2`) gave a 67 KB adapter. Step 3 (`result.WJdpBZ`) gives a 110 KB
  adapter, NEEDED `libcom.xiaomi.metadatautils`, `libcamera_metadata`, `liblog`, `libc++`,
  `libdl`, `libc`. The step 3 result also ships `vendor/etc/hyos_micam.conf`.
- Step 4 (`result.rtVSZF`) gives a 141 KB adapter. libui is now among its NEEDED. The result
  also ships `test/hyos_micam_probe` (31 KB), which is outside `vendor/` and never installed.
  - The service NEEDED are `libmicamera_aidl_provider`, `libbinder_ndk`, `liblog`, `libc++`,
    `libdl`, `libc`.
- After the device test (`result.JqVvbe`):
  - `service/processgroup_compat.cpp` gives the service the unmangled
    `SetTaskProfiles(int, const std::vector<std::string>&, bool)`. rodin's `libcameraopt.so`
    imports it, and only the MediaTek vendor `libprocessgroup` exports it; the LineageOS one has
    only the AOSP `span<const string_view>` form. The service exports the symbol
    (`--export-dynamic-symbol`, checked by the build), so the linker finds it in the global group
    for libcameraopt and for any library loaded later. It forwards to the AOSP form through
    `dlsym`.
  - `Metadata::update` grows the buffer before adding a tag. Before, the first add failed and
    libcamera_metadata logged `entry_count == entry_capacity, tag ... dropped` (the entry was
    added on the retry).
  - `--no-register` ends with `_exit`: returning from `main` ran the static destructors under
    the running core threads (`FORTIFY: pthread_mutex_lock called on a destroyed mutex`).

Device load test (`scripts/micam_test_kit.sh`):

- `prepare` builds the kit. It takes the NEEDED closure of `libmicamera_aidl_provider` and
  `libmicamera_hal_policy`, resolved like the vendor linker: port vendor, then LLNDK, then
  rodin vendor/odm. The result is 43 rodin libraries, none of them MediaTek, plus the rodin
  `/odm/etc/camera` configuration, 65 MB in total.
  - `libmialgoengine_custom.so` is left out on purpose (step 5).
  - The kit holds Xiaomi binaries, so it stays in `out/` and on the test phone.
- `run` uses ADB and KernelSU root. `run.sh`
  (`modules/exynos990/micam_adapter/tests/load_test_device.sh`) works like this:
  - It stops the LineageOS camera provider (`vendor.camera.provider`) for the run and starts it
    again afterwards, so only one process drives the Samsung HAL.
  - It opens a private mount namespace (`busybox unshare -m`, `--make-rprivate /`) and lays
    the kit over `/vendor` and `/odm` with overlayfs. Nothing is written to the partitions.
  - It runs `hyos_micam_probe` on each camera of `--cameras` (default `0 1 2`), then the
    service, both from `/vendor/bin/hw`, so the vendor linker namespace applies.
  - With `--app` it runs the service registered as `ICameraProvider/internal/0` instead (120 s
    by default, `--seconds`), stopping the camera app before and after; the camera app is used
    meanwhile. The kit is the tree of `scripts/micam_stack.sh` plus the probe.
  - The probe results (`probe-<camera>.txt`) and last frames (`frame-<camera>.i420`) are
    collected with the logs.
  - It collects the exit code, the logcat (full and filtered) and new tombstones into
    `out/micam-adapter/<device>/test-logs/<UTC>/`.
- What the test should answer:
  - whether the sessions work on the Samsung HAL: buffer import through libui, 60 frames per
    camera without errors, frame rate, and a sane image;
  - whether the linker resolves the rodin closure on our vendor;
  - whether the Samsung module loads in the MIVI process and the core accepts the three
    cameras (`updateStaticInfo`, mock cameras, `updataMergedStaticInfo`), and which tags it
    still misses;
  - whether `IBGService` registers without a VINTF entry;
  - which SELinux denials appear. The service runs in the su domain, so they are not
    representative; the real domain comes with the port module.

## Device results

First run on the S20+ LTE (04/12/2026, ROM 0.2.8, logs in
`out/micam-adapter/y2slte/test-logs/20261204T*`):

- Session probe: PASS on cameras 0, 1 and 2. Each ran 1280x720 YUV (`0x23`, producer usage
  `0x20003`, 9 buffers), 60 frames, 60 shutters, 120 results with metadata, no errors, 16.6 fps.
  - The front camera frame shows the scene (dark room). The rear frames are sensor noise (mean
    luma 2.5, peak 12): the phone was lying on its back.
  - The buffer import through the vendor libui works inside the overlay namespace.
  - The 16.6 fps is not explained yet. The likely cause is the dark room: the preview template
    lets auto exposure stretch the frame time. To recheck with light.
- Service: the first run failed to link (`cannot locate symbol "SetTaskProfiles" referenced by
  libcameraopt.so`).
  - A static check of the whole closure against the phone's `/vendor`, `/odm` and the system
    libraries that the vendor namespace links found nothing else missing
    (`libOpenCL.so` exists, as a link to the Mali driver).
  - After the fix the MIVI stack loads. The core takes our adapter, the Samsung module (API
    0x206, 6 public cameras), the three cameras with their roles (143, 136 and 129 entries) and
    adds its own vendor sections (289 → 292 sections, 961 → 976 tags). The provider is created,
    and the process exits cleanly with no tombstone.
  - The Samsung HAL logs that the fusion and IDDQD plugins (`libtriple*_interface.so`,
    `libIDDQD_interface.so`) are missing. That is the same as with the LineageOS provider.
  - `IBGService/default` is not registered without a VINTF entry. The HyperOS Gallery also asks
    for it (`hyper_gallery_app`, `NAME_NOT_FOUND`), so the port module should declare it.
- The LineageOS provider starts again after the run.

Second run, the HyperOS camera app (04/12/2026, `micam_test_kit.sh run --app`):

- The service registered as `ICameraProvider/internal/0` (stopping the LineageOS provider is
  enough; the instance is the one the LineageOS VINTF declares). cameraserver listed 5 cameras:
  the 3 of the adapter and the 2 MIVI mock cameras.
- First attempt: the app crashed at start-up (`NullPointerException` in `n9.d.H0`). The app
  builds its feature list from every *declared* vendor tag (`CameraMetadataNative.getAllVendorKeys`)
  and then reads a declared static tag without a null check:
  `com.xiaomi.camera.supportedfeatures.cinelook` had no value. `hyos_micam.conf` now declares
  the static (characteristics) tags of the app only when it sets a value (304 dropped, 457 tags
  left); request and result tags stay.
- Second attempt: the app opened with the preview and took a photo (the user: "post-processing
  still broken", expected before step 5). The service then died with SIGSEGV in
  `android::GraphicBuffer::~GraphicBuffer` (vendor libui), from `mihal::ImageBuffer` while
  `mihal::Session::processVendorRequest` tore the `Previewer` down.
  - The MIVI core allocates 256 bytes for each `GraphicBuffer` (`new(256)` before the libui
    constructors), the size of rodin's libui; the LineageOS libui destructor reads up to offset
    272. Every GraphicBuffer the core made overran its heap block.
  - Fix: the service loads rodin's libui from `/vendor/lib64/mivi` (RUNPATH, first NEEDED;
    the linker keeps one `libui.so` per soname, so the core, the adapter and the Samsung HAL in
    that process all use it). rodin's libui allocates through the AIDL allocator V2 and the
    Stable-C mapper (`mapper.exynos990_compat`) that the vendor already has. Its exports cover
    every libui symbol the process imports except
    `Singleton<GraphicBufferMapper>::getInstance()`, which the adapter now binds weakly; without
    it the adapter constructs the mapper once, as the core does. Not retested on the device yet.

Third series, the camera app with rodin's libui (04/12/2026, late; logs in
`out/micam-adapter/y2slte/test-logs/20261205T00*`–`T0124*`):

- No more crash, but a dark preview. Four problems were found and fixed in turn:
  1. With rodin's libui every `importBuffer` failed (error 2). The adapter no longer uses libui:
     `src/gralloc.cpp` imports straight on the vendor gralloc1 module (`native_handle_clone` +
     `retain`, `release` on free), as the passthrough HIDL mapper does.
  2. The buffers of the core's internal streams do not come as a native handle but as a pointer
     to the `handle` field of their `ANativeWindowBuffer` (a `buffer_handle_t*`: +0 the handle,
     +8 the usage 0x20000, then zeros). `importBuffer` accepts both (a native handle starts with
     version 12).
  3. The core's first request carries no buffer, only settings; camera3 refuses it (-EINVAL),
     the MediaTek HAL takes it. The adapter keeps such a request from the HAL, notifies
     `ERROR_REQUEST` for its frame and carries its settings to the next request.
  4. The core's settings are a delta (10 entries, no `aeTargetFpsRange`): the Samsung HAL
     started its pipeline at frame rate 0, FLITE refused `S_FMT` and no frame came. The first
     request after each configuration now gets the HAL's PREVIEW template under the core's
     settings (108 entries, 8-30 fps); the HAL then runs (3AA/ISP first frame done).
- State at the end: the HAL returns results and shutters, but the core stops sending requests
  after the 11th, always one buffer of the ZSL stream; the preview stream is never used and the
  preview stays dark. Both internal streams come at 4032x3024 (`ratio` 0). The working idea: the
  core builds the app preview from its internal streams through the realtime plugins
  (`hwhalproc`/`hwproc`, MediaTek-only, plan step 5), and keeps the ZSL buffers meanwhile.
- Tried without effect: the MediaTek `0x1000` stream (stream_prop 17) kept as YCbCr_420_888
  (kept in `scripts/micam_stack.sh`: it gives the photo modes a second internal stream), and
  `OverrideRequestedConfiguration.opModes` (nezha's bypass switch in `overridesettings.json`)
  with 32773/36869 (not kept). `persist.vendor.camera.mivi.loglevel` does not bring the core's
  logs to logcat (they go through the Xiaomi `libcamlog`).
- The first app run that showed a preview (with the LineageOS libui) probably took another
  path, since the core's internal buffers could not be made with that libui; to confirm.
- The kit now opens the camera app by itself in `--app` (after cameraserver lists the 5
  cameras) and saves screenshots at 10 and 25 s; the adapter logs request, result and shutter
  counts and the first settings.

Fourth series, autonomous runs with the phone in a lit place (04/12/2026, 22:30–23:00; logs in
`out/micam-adapter/y2slte/test-logs/20261205T013*`–`T0155*`):

- The core's logs: `midebug` prints only with `Mivi3LogLevel` <= 4 and the group enabled in
  `Mivi3LogGroupsEnable` (`mivisettings.json`; rodin ships 5 and 0). The kit now sets 2 and all
  groups, and `MiCamHAL`/`MiAlgoEngine` show in logcat. (`libcamlog` writes `/dev/camlog`, a
  Xiaomi kernel device; it carries the sensor logs, not these.)
- Preview chain, in order:
  1. `mivistreamformat.json` names the preview source by format (`prevType` 0: 4096). With the
     stream rewritten to 35 the core found no preview input and ran the realtime graph with no
     input. `scripts/micam_stack.sh` now rewrites this file the same way (4096, 17, 8705, 32,
     54, 9476 → 35; 8222 and Y8 out). The requests then carry both internal streams.
  2. The algorithm engine maps buffers with `mmap(handle->data[fd index])`. The index is the
     third int of `mialgo2::MiaPlatformInfo::getInstance()::instance`, set to 1 by the MediaTek
     build (the MTK gralloc image fd). The Exynos handle has the image in `data[0]` (18 MB for
     4032x3024) and a 4096-byte metadata buffer in `data[1]`, so every mmap got EINVAL. The
     service now defines that static and its guard, initialized to `{1, 1, 0}`, and exports
     them (`service/processgroup_compat.cpp`); every library binds to the executable's copy.
  3. Internal streams with no usage get 0x20033 (camera write + CPU read/write often), as
     rodin's RAW streams.
  4. The engine needs `libmialgoengine_custom.so`: without it, `MiaOfflineSession::process`
     dereferences a null manager. A minimal one (manager with null customizations, in the
     scratchpad only) got further: the preview pipeline then aborted in
     `Pipeline::getOutputLinks` with instances of the front snapshot graph. The pruner and
     session customizations need their real semantics (plan step 5). With a null pruner the engine
     crashes in `Pipeline::postProcTask` copying the pruner's `PipelineInfo`: the pruner must
     return the pruned graph.
- The preview graph: rodin's `simplepreview` uses MediaTek and ArcSoft plugins
  (`hwhalproc`, `asdasync`, `facebeautypreview`...). Tried in the kit only: the portable
  `memcpy` plugin with a source → memcpy → sink graph. `memcpy` needs input and output of the
  same size, and the internal preview stream comes at 4032x3024 (`width`/`height` in the stream
  config are parsed but did not change the size), so a scaler step is still needed.
- Also found, not applied: the compat Stable-C mapper (`vendor/AIDL graphics`) answers
  metadata only for buffers it imported, and estimates `ALLOCATION_SIZE` as stride × 2 × height
  for YUV (larger than the real dma-buf, so a mapping of that length fails). A kit-only build
  that also answers valid raw handles and returns the dma-buf size (`lseek`) made the engine's
  size right. Whether the port mapper should change is open; the fifth series shows the engine
  needs it (see below).
- Also tried without effect: rodin's libui forced off `Gralloc5` (to the HIDL 2.1 mapper).

Fifth series, autonomous runs with the phone locked (05/12/2026, 04:00–04:40; logs in
`out/micam-adapter/y2slte/test-logs/20261205T07*`). The kit opens the camera with the secure
(lock screen) camera action, so a locked phone works.

1. `libmialgoengine_custom.so` is ours now (`custom/engine_custom.cpp`, section "Engine
   customization library"). The MediaTek vtables were read from rodin's binary: the pruner has
   9 slots and its slot 7 returns a 24-byte object through x8, which the scratchpad version
   did not fill. The `Pipeline::postProcTask` crash stayed, though, and its real cause was
   elsewhere: `getRawPipelineInfo()` is `[session+568]+8`, the session's `PipelinePruner`,
   created at the end of `MiaOfflineSession::buildGraph`. `buildGraph` failed because no node
   of the graphs could load its plugin (the stack shipped no plugin), and the engine ran the
   pipeline anyway.
2. The stack now ships the CPU-only engine plugins (`memcpy`, `movieeffect`,
   `movieeffectneon`, `swflip`, `swjpegencode`) and the ZSL selectors. `scripts/micam_graphs.pl`
   rewrites the 49 engine graphs: every node whose plugin is missing is bypassed (the link into
   its input port 0 joins its output links). Result: no node fails and no crash.
3. Requests then still stopped at 12. cameraserver said "Camera 0 does not support HAL buffer
   management for stream id 0": the core manages the app's buffers itself (MiHal3BufferMgr,
   `requestStreamBuffers` towards cameraserver), which needs
   `android.info.supportedBufferManagementVersion` = HIDL_DEVICE_3_5 in the characteristics.
   The Samsung HAL does not declare it, so the core marked the stream BROKEN. The adapter
   now adds it (`src/provider.cpp`).
4. With HAL buffer management on, the core also hands its internal streams without buffers
   (bufferId 0 and an empty placeholder: `0 0 ptr ptr 0x3c 0`). The adapter now asks the core
   for them (`IMicamDeviceCallback::requestStreamBuffers`, `fetchBuffers` in
   `src/session.cpp`; `isEmptyBuffer`/`findHandle` in `src/gralloc.cpp`, which read through
   `process_vm_readv` so a wrong guess cannot fault). The core answers synchronously.
5. cameraserver's Xiaomi extension (`/system_ext/lib64/libcameraimpl.so`) writes seven
   `com.xiaomi.sessionparams.*` session tags that rodin has in the MediaTek tag table. Now
   declared in `hyos_micam.conf`: clientName and activityName (strings), operation,
   customizeFunctionMask, trdCloudSwitch, cameraxConnection, MiStreamUsecase. clientName gets
   through now ("com.android.camera in white list"). customizeFunctionMask and trdCloudSwitch
   still fail with -38 (INVALID_OPERATION, wrong type guessed); fixing that is open.
6. Then the private preview pool ran out: stream 65539 (`isPrivPreview`, 4032x3024, the
   realtime input) had all 30 buffers busy. The streaming darkroom does work: the policy
   builds `RTPreview_Single_Cam_0_OpMode_0x8005` in `buildStreamingDarkroomConfigOverride`,
   and each frame goes to an engine session. (The "unsupport signature" line comes from
   another `RealtimePostProcessor`, built with an empty signature.) That session failed in
   `MiaImage` with "invalid address bufferSize: 24385536" (4032 × 3024 × 2, the compat
   mapper's `ALLOCATION_SIZE` estimate). With the kit-only mapper build from the fourth series
   (metadata for raw handles, real dma-buf size), the pipeline runs nonstop: 1057 requests and
   1051 shutters in 40 s (about 26 fps), no pool exhaustion, no crash.
7. The preview still does not reach the app: app streams 0 and 2 stay pending
   (Mivi-GuardMonitor "pending timeout"). The darkroom creates its engine session with
   `processMode 0` (offline) and `cameraMode 1`. `MiaOfflineSession::selectPipeline` (a table
   in code, indexed by cameraMode at `MiaCreateParams+0` and operation mode at +4) then picks
   `frontsinglesnapshot.json`, a snapshot graph with no preview outputs. The engine logs
   `output num 0` for every frame. Open: how the core sets processMode/cameraMode for the
   streaming darkroom (cameraMode 1 looks like "front" for a rear camera), so the engine
   picks a preview graph (`simplepreview.json`/`normalpreview.json` exist in the table).

8. Cause of 7 found (04:37): the signature comes from the tag
   `com.xiaomi.mivi2.streaming.postSessionSig` of the darkroom configuration
   (`Session::createStreamingDarkroom` reads it by name). The policy could not write it because
   the tag was not declared (rodin has it in the MediaTek table), so the processor got an empty
   signature: processMode 0, snapshot graph. `cameraMode` was right (role 0 → 1, rear main;
   front → 17, `getCameraModeByRoleId`). `hyos_micam.conf` now declares
   `com.xiaomi.mivi2.postSessionSig` and `com.xiaomi.mivi2.streaming.postSessionSig` (strings).
   The engine then picks `SimplePreview`.
9. The bypassed `SimplePreview` left `virtualSinkbuffer` with no output (it only fed the
   bypassed AsdAsync), and the engine aborted in `Pipeline::getOutputLinks`.
   `scripts/micam_graphs.pl` now also drops the nodes left with no output link. The graph
   becomes SourceBuffer → SinkBuffer1. The engine puts its own `newMemcpyInstance` between them
   and acquires the app's preview sink (1440x1080, NV21 0x11, stride 1472). `memcpy` refuses:
   the input is 4032x3024, YCbCr_420_888 0x23.
10. A scaler is needed. `PluginUtils::miReSize` takes only one Xiaomi format (12633). Kit-only
    test: a copy of rodin's `memcpy` plugin with its size/format checks removed and its
    `miCopyBuffer` import renamed to `hyos_micam_resize`. That function is a nearest-neighbour
    resize exported by the service (`service/resize_test.cpp`, test only), called as
    (input, output) with the `MiImageBuffer` layout (format, width, height, stride, scanline,
    planes, `plane[]` at +24). Chroma was read from `plane[1]` and faulted, so chroma is neutral
    for now. Result with the kit-only mapper: no crash, 1057 requests in 40 s, and **the app
    preview area turned from black to green**. The app gets frames from the pipeline now, but
    they are zeros: what the resize writes does not reach the app's buffer. Open: the fd/plane
    layout of the app's NV21 buffers on the Exynos gralloc (the engine maps
    `data[MiaPlatformInfo index]`, 0) and the input UV plane. The logcat ring buffer overflowed,
    so the first imports and the resize's own log line were lost; the next run should save
11. Write mapped (05/12/2026, 05:05–05:13; logs in
    `out/micam-adapter/y2slte/test-logs/20261205T0808*`–`T0812*`). The kit now saves logcat
    while the test runs, and the resize logs, for each plane, the `/proc/self/maps` region
    holding it. Findings:
    - the call is (output, input), as `miCopyBuffer(dst, src)`: the first argument is the app
      sink (1440x1080 NV21, `anon_inode:dmabuf_ion`, 2280 KiB), the second the private preview
      (4032x3024 0x23, 17864 KiB). The swap in 10 was wrong: the green run wrote into the input;
    - the app sink is announced with stride 1472 and chroma at +0x184200 (1472 × 1080), but the
      dma-buf holds 1440 × 1080 × 1.5 (2334720 bytes, page-rounded): the real layout is
      stride 1440, chroma right after the luma. Writing with 1472 overran the buffer (the first
      fault). The test now takes the width as the stride when the region cannot hold the
      announced layout. Where the 1472 comes from (the compat mapper's stride or the core) is open;
    - the input chroma is at +0xBA0C00 (4032 × 3024), inside the buffer, in the same chroma order as the app sink: the owner confirmed the colors
      of the unswapped run (the swapped one was wrong).
    **Result: the HyperOS camera app shows the live preview from the Samsung sensor through MIVI**
    (kit only: a copy of rodin's memcpy plugin pointed at the service's `hyos_micam_resize`;
    the compat mapper fix is now in `src/mapper.cpp` of `vendor/AIDL graphics`, tested in the kit). Still open (the "180°" turned out to be the phone placement): the dark exposure (dark room); a real scaler plugin; the allocator stride (1472 against the real 1440).

Tried and dropped: `ratio` in the stream configuration is an aspect ratio (1.0 gave a
3024x3024 private preview), not a scale. A kit-only `memcpy` plugin patched to call
`PluginUtils::miReSize` was not needed: the preview does not go through the graph files the
way it was assumed.

Sixth series (05/12/2026, night, photo through the kit; logs `test-logs/20261205T2237*` to
`T2302*`, shutter pressed through `su -c input tap`):

1. The preview stays live and right through every capture; no crash; no photo saved.
2. Master camera: `masterId 0` after the activePhysicalId fix.
3. STILL_CAPTURE: the six photo requests carry only the full-size internal stream; the Samsung HAL
   sends such a request through its reprocessing path and stalled ~2 s. The adapter now sends
   them as PREVIEW.
4. ISP output: with only the full-size stream in a request the HAL turned off
   `MCSC_PREVIEW_CALLBACK` and returned the buffers unfilled. The adapter adds a companion buffer
   of each missing preview-set stream and gives it back to the core (experimental).
5. Source port: the multi-frame photographer sends its frames to port 3; the graph rewrite now
   copies the source-port-0 links from port 3 where rodin read port 3, and the photo pipeline is
   built with `swjpegInstance1`.
6. `IBGService`: the core's request thread waits ~2 s for the app's callback after the shutter;
   the HAL idles, the frames return after the core's 1.5 s wait, and the capture fails. The kit
   cannot register `IBGService` (VINTF) and the app may not find it (SELinux); the port module
   covers both, so the photo test needs a vendor image with it.

Seventh series (06/12/2026, test vendor image with the port module flashed; logs
`out/micam-vendor/y2slte/test-logs/20261206T13*`):

1. `hyos_micam_service` runs from init as the camera provider, `IBGService/default` is registered.
2. SELinux: the camera app runs in `platform_app_36` (Android 17 targetSdk 36 domain); the module
   now allows the `_36` app domains too, and the app connects to `IBGService`.
3. No more 2 s stall: the six photo frames return in ~0.3 s; the app reports success.
4. Graphs: port 0 (RAW anchor in rodin) never gets an image here; the SourceBuffer port-0 links
   now move to port 3 in the graphs that read port 3. `swjpegencode` encodes the 4032x3024
   JPEG and the app saves it (first photo through MIVI).
5. Colors: rodin's plugins read YCbCr_420_888 as NV12, the Samsung HAL writes NV21; the adapter
   swaps the chroma of STILL_CAPTURE frames in place. Colors right.

Eighth series (06/12/2026, the scaler leaves the kit; logs
`out/micam-vendor/y2slte/test-logs/20261206T134832Z` and later):

1. `service/scaler.cpp` replaces `resize_test.cpp`: `hyos_micam_resize(output, input)` scales
   semi-planar 4:2:0 with libyuv `NV12Scale` from the vendor's `libyuv.so` (loaded on first use;
   nearest neighbour without it), copies planes when the sizes match, and keeps the packed-layout
   check of the app sink (stride 1472 announced, 1440 real, chroma after the luma; decided once
   per buffer from `/proc/self/maps`).
2. `scripts/micam_stack.sh` now patches rodin's `com.xiaomi.plugin.memcpy.so` itself (the
   `miCopyBuffer` import renamed to `hyos_micam_resize`, the three `b.ne` of the width, height
   and format checks in `MemcpyPlugin::processRequest` at 0x44b0/0x44c0/0x44d0 turned into NOPs,
   refusing any other rodin build), so the port module installs it; byte-identical to the
   kit's copy.
3. First flash: a plane pointer bug (the packed check skipped when the engine gave `plane[1]`)
   wrote past the app buffer (SEGV); fixed. Then the box filter took 20-50 ms per 4032x3024
   frame, the preview fell to ~18 fps and the app closed after ~2 s with ERROR_CAMERA_DEVICE.
   Cause: the core's FPSChecker (`libmicamera_fps_checker.so`, `updateFrameDropResult`) writes
   its frame-drop info into `xiaomi.performance.dump.enabled` on a buffer-only result
   (`partial_result 0`), and cameraserver closes the device on the malformed result. The tag
   is resolved through the adapter and skipped when unknown, so `hyos_micam.conf` no longer
   declares it; the scaler uses the bilinear filter (it reads only the source lines it needs)
   and logs its average time every 120 calls.
4. With that the preview ran at ~24.7 fps (bilinear 16-19 ms) and the photo was saved, but
   cameraserver's in-flight list grew to 889: the app's second stream (1440x1080 NV21,
   useCase 0x10002, realtime) was requested on every frame and never filled. The realtime
   post-processor sends the engine one output per app stream; in rodin's preview graphs the
   port-0 one is the built-in `virtualSinkbuffer` (which also feeds AsdAsync), and the graph
   rewrite had dropped it with AsdAsync. `scripts/micam_graphs.pl` now turns a virtual sink
   left with no output into links to `SinkBuffer` on the same port.
5. With both sinks fed straight from SourceBuffer port 0 the engine put a single
   `newMemcpyInstance` in front of both, with the same input twice, and it waited for the second
   image forever (~3 fps, frames dropped). The rewrite now gives each such sink its own memcpy
   node (`hyosScaleInstanceN`; rodin's `normalpreview` declares memcpy the same way): both
   streams came back (~15 fps), but two bilinear scales per frame still made the post-processor
   drop frames. The scaler now cuts the output into 4 bands scaled in parallel (libyuv
   `ScalePlane` + `UVScale`): 12-13 ms instead of 16-19 (memory bound).
6. The drops were not speed: the post-processor queue grew by one per frame from frame 0. A
   realtime source port hands its image to one node only, and the second scaler waited for
   frame 0 forever, so no record was ever deleted. The scalers are now chained: SourceBuffer
   -> scaler 0 -> SinkBuffer1 (app preview), scaler 0 -> scaler 1 -> SinkBuffer (the app's
   YUV stream, a 1440x1080 copy); node outputs fan out as rodin's swjpegencode does. Result
   (run `20261206T141437Z`, then odm flashed): no in-flight warning, no dropped frame, both
   streams back every frame, the plugins 9 ms on average, photos saved by tap and by the
   volume key with right colors (`IMG_20261206_111501.jpg`, 3024x4032). The preview rate
   (~15.8 fps) is the sensor's own frame interval in the dark room (~68 ms between shutters).
   But the app preview was solid green (screenshots of run `20261206T142745Z`): a node whose
   output port feeds a sink and another node gets two output images on that port, an internal
   buffer sized from its input (4032x3024) and the sink's (1440x1080), and the memcpy plugin
   writes only the first, so scaler 0 never wrote the app preview.
7. The graph now takes rodin's own shape (`WPEPQ -> virtualSinkbuffer -> AsdAsync`, port 1 to
   `SinkBuffer1`): SourceBuffer -> scaler 0 -> `virtualSinkbuffer` (the port-0 sink, the app's
   YUV stream, and also an image source) -> scaler 1 (a 1440x1080 copy) -> `SinkBuffer1` (app
   preview). The virtual sink of the original graph is put back (`dualbokehpreview`'s port-0
   sink is `SinkBuffer0`; graphs without one, as `frontdualviewvideo`, get one with rodin's
   NodeMask 1536). Tested with a bind mount (run `20261206T143244Z`): live preview with right
   colors, queue at 0 over 1500 frames, no error, photo saved (`IMG_20261206_113405.jpg`,
   4032x3024). Odm `5c559d0f…` flashed with the 16 rewritten graphs.

### Video, zoom, focus, exposure and beauty (06/12/2026)

The owner's test of the photo build (vendor `c5eb79f2…`) found: tap to focus crashed the app,
video did not open, beauty crashed the app, exposure compensation only flickered, zoom did
nothing, and the quick thumbnail had wrong colors (the gallery photo was right; fixed on 23/12/2026, see "The quick
thumbnail's colors"). Runs in
`out/micam-vendor/y2slte/test-logs/20261206T15*`.

1. Tap to focus: the Samsung HAL sends `afState` in a partial result without `afMode`, and the
   app reads `afMode` there without a null check (`MiCamera2.processAfResult`). `resultCopy`
   adds the last `afMode` sent to the HAL to such results. Tested (bind mount): focus runs and
   completes, no crash.
2. Video, engine: `RTVideo_..._RearSimpleVideo` failed in `MiaOfflineSession::initialize`
   ("invalid params": no input frame info). rodin's video modes carry the MediaTek private
   stream (`0x1000`, and `0x2504` UFBC for 4K) without `stream_prop`, the MediaTek HAL knowing
   it by format; once rewritten to 35 it was an ordinary snapshot stream. `micam_stack.sh` now
   gives those streams `stream_prop` 17 (the private preview bit, `isPrivPreview`) and keeps
   `0x2504` as 35.
3. Video, graphs: rodin's realtime video graphs have only pass-through nodes left after the
   bypass (`com.xiaomi.plugin.virtual`, the movie effects), which the engine prunes per frame;
   it then wrote the three sinks with one `newMemcpyInstance` in the BLOB format of port 2
   (`GetOutputError` on every frame). `micam_graphs.pl` collapses such graphs (more than one
   sink, only pass-through nodes left: 15 graphs) into source → sinks, and the scaler rule
   gives them the preview shape (source → scaler → `virtualSinkbuffer` → one scaler per other
   sink). The movie effects are lost for now; port 2 (the video snapshot, BLOB) is fed by a
   memcpy scaler, so a video snapshot will not be a JPEG yet.
4. Video, service crash: the scaler then wrote past the end of the 1920x1080 preview buffer
   (stride 1920, the engine's `plane[1]` after an aligned scanline, SIGSEGV in `UVScale`;
   tombstones 45/46). `scaler.cpp` checks each buffer once against its mapping: a stride that
   does not fit is taken as the width, and a chroma plane that runs past the end follows the
   luma.
5. Zoom and exposure: the core sends partial settings (only the changed entries) on the
   requests where something changes; camera3 takes non-null settings as the complete set, so
   the Samsung HAL put the crop region and the exposure compensation back to their defaults on
   the next such request (the crop held for frames 185 and 189 only). The adapter now keeps the
   accumulated state (template under everything the core sent since the configuration) and
   sends it whole; AF and precapture triggers go back to IDLE and a STILL_CAPTURE intent to the
   last steady intent after one request, which is resent once so a "repeat" never repeats a
   trigger. Tested (bind mount): 2x zoom in the preview; focus triggers start and end.
6. Beauty: without `com.xiaomi.camera.supportedfeatures.beautyVersion` the app takes version 2,
   adds the old 3D beauty tab (type "1") and its panel throws `unknown beauty type: 1`.
   `hyos_micam.conf` sets it to 3 (`byte`): the panel is built from the HAL JSON scenes.
   Tested (bind mount): the panel opens, no crash. Beauty has no effect until rodin's ArcSoft
   plugins (`skinbeautifier`, `facebeautypreview`, `beautydeformation`) are in the stack.
7. Quick thumbnail: not explained yet. cameraserver refuses the core's format override on the
   app's YUV stream ("Format override not allowed for format 0x23"), so its chroma order is the
   allocator's; a swap (NV21 written, NV12 read) would turn red into blue in the thumbnail only.
   Needs a test on a colored subject.

Vendor `6fe3e36d…` and odm `d263e0da…` flashed with all of the above; device test pending.

8. Video preview, after the owner's test of that image (blurred preview, no video options): the
   engine asked the HAL for the recording (port 1) and video snapshot (port 2) buffers on every
   preview-only video request; `RealtimePostProcessor::getBuffer` failed, the HAL failed the
   whole request (`processErrorPreviewRequest`) and the app's preview never got a frame.
   rodin's `MtkPrunerCustomization::disablePortSelect` reads `xiaomi.video.output.count` (the
   HAL core writes it) and cuts the branches past it, with entries in
   `map<"<pipeline>_<instance>", set<disablePort>>` (`disablePort` = {port, output}, ordered by
   output * 100 + port; output 1 cuts the links leaving that output port, 0 the links into that
   input port: `PipelinePruner::pipelinePortPrune`). Our `libmialgoengine_custom.so` now does
   the same for our graphs: it links the platform libc++ and `libcom.xiaomi.metadatautils`,
   reads the count with `MiMetadata::find` and cuts both sides of `hyosScaleInstance<port>` for
   ports count..2 (`scripts/micam_graphs.pl` now names each sink scaler after its sink port).
   The tag is declared in `hyos_micam.conf` (`int32`). Two engine rules shaped this, both seen
   on the device: a virtual sink left without children is pruned with its whole chain (no link
   left, no frame), and `Pipeline::getOutputLinks` aborts on any node whose output links are
   gone unless its name contains `AsdAsyncInstance` (hard-coded; rodin's virtual sinks always
   feed `AsdAsyncInstance0`). So the generator gives every virtual sink with scalers an
   `AsdAsyncInstance0` terminal running the memcpy plugin (NodeMask 1; rodin's asdasync plugin
   is MediaTek and ArcSoft only), which does nothing without an output buffer. Tested (bind
   mount of the library, the conf and the regenerated rearsimplevideo/simplepreview graphs):
   live video preview at 1920x1080 with the app's resolution and FPS options (1080, 30), no
   failed frame; the photo preview unchanged. Recording: the count follows the requests (2
   while recording), 282 recording frames came back OK, but after ~3 s preview buffer requests
   to cameraserver failed (`request buffer from streamId:0 failed`) and the app's recorder
   stopped with `what=1 extra=90005`. Open; the 4032x2268 source scaled twice per frame
   (15 ms per scale) is the first suspect.
10. **Recording works** (06/12/2026; vendor 4aee346c, odm a888e5f3 flashed through fastbootd):
    the app recorded 11.3 s of 1280x720 HEVC at 30 fps (339 frames) with AAC audio, right colors
    in the file and the preview. The cause was the recording stream's format: the MIVI core
    (MediaTek policy) gives every IMPLEMENTATION_DEFINED app stream the override format NV21
    (0x11), which the Exynos OMX encoders refuse (`HAL format(0x11) is not supported`), so the
    encoder never took a frame, cameraserver ran out of recording buffers and the recorder
    stopped. Steps, each seen on the device:
    - `src/record_format.cpp` wraps `configureStreams` of the MIVI AIDL session
      (`libmicamera_aidl_device.so`, both session vtables, through the exported vtable symbols;
      the vtable size comes from the library's `.dynsym`, bionic has no `dladdr1`): a stream the
      core returns as NV21 with the VIDEO_ENCODER usage goes to cameraserver as
      `HAL_PIXEL_FORMAT_EXYNOS_YCbCr_420_SP_M` (0x105, NV12 with luma and chroma in two
      DMA-BUFs, then the 4 KiB metadata). The core keeps treating it as NV21.
    - First try 0x123 (single-buffer NV12N): the engine could not map it (the mapper's 4-byte
      estimate ran past the image buffer), and once sized, the encoder refused it with
      `VIDIOC_QBUF` EFAULT: the OMX encoders' input port is `PLANE_MULTIPLE` (all of them, in
      the LineageOS OMX source), so plane 1 was the handle's second fd, a 12 KiB side buffer.
      0x105 is the format the Samsung camera records in and the encoders share without a copy.
    - The engine maps `data[0]` only: the mapper's ALLOCATION_SIZE for 0x105 is the luma
      buffer's own size, and it keeps a duplicate of the chroma fd under the luma DMA-BUF's name
      (`/proc/self/fd`, as `/proc/self/maps` shows it: `anon_inode:dmabuf_ion-N`), exported as
      `hyos_mapper_nv12m_chroma` (`docs/aidl-graphics.md`).
    - The scaler (`service/scaler.cpp`) reads the name of the output mapping, asks the mapper for
      the chroma, maps it once per buffer (at most 16 kept) and writes the chroma there in U-V
      order. It no longer tells layouts apart by mapping size only: a Mali NV21 1280x720 preview
      buffer and a recording buffer had mappings of the same length; the layout cache is keyed
      by mapping name and address (the engine maps buffers again at reused addresses).
    - Testing: libraries can be bind-mounted with `vendor_file`/`same_process_hal_file`, but
      the KernelSU `su` domain cannot relabel to `hal_camera_default_exec`, so a change to
      `hyos_micam_service` needs a vendor image (fastbootd). The core's logs overflow the logcat
      ring: stream `adb logcat -b all` to a file during a test.
    Still open: `Camera3-OutputUtils: Physical device not found in device info map` on every
    result (cameraserver skips the physical metadata of results that carry it; harmless so far),
    the video snapshot (port 2), 1080p and 4K recording, front camera recording.

11. **60 fps video** (06/12/2026, the owner reported that only 30 fps was offered; bind-mount test,
    not in an image): 1080p at 60 fps records (`VID_20261206_171310`, 598 frames in 10 s, HEVC
    1920x1080 with AAC, right colors). Two steps:
    - The app offers 60 fps for a video size only when the size is in its custom HFR table
      (`s2.f0.K`, read by `n9.e.v0` as width, height, fps triples, stride
      `NumberOfStructureParameters`, 3 when absent). `Build.HARDWARE` exynos990 is neither
      MediaTek nor franklin, so the app reads the Qualcomm name (`la.e` case 4):
      `hyos_micam.conf` declares `org.quic.camera2.customhfrfps.info.CustomHFRFpsTable` (int32)
      with 1920x1080@60 and 3840x2160@60, the Samsung HAL's 60 fps video configurations
      (`samsung.android.scaler.availableVideoConfigurations`). `tests/config_test.cpp` accepts
      that section besides the Xiaomi ones.
    - At 60 fps the app uses operation mode 0x803c, which the core sends straight to the HAL
      (no MIVI graph; the adapter maps vendor modes to NORMAL), with the frame rate only in the
      requests. The Samsung HAL sizes its ISP buffers in `configure_streams` from the session
      parameters: without a frame rate there it allocated for 30 fps (BDS 2688x2016), and the
      first 60-60 request switched to the 4032x2268 sensor mode, whose 3AA output buffers it
      never had (`VIDIOC_QBUF` EINVAL on `3AA_PREVIEW` with fd 0, every request failed, black
      preview). The HAL lists `samsung.android.control.recordingMaxFps` (0x80000040) in
      `samsung.android.request.availableSessionKeys`; `src/session.cpp` (`withRecordingFps`)
      adds it to the session parameters when a configuration has a VIDEO_ENCODER stream and
      records above 30 fps (the session's AE target range, or mode 0x803c).
    The owner then found the 60 fps preview dropping and coming back about once a minute. At
    60 fps the Samsung HAL keeps up to 8 of the preview stream's 9 buffers in flight. When the
    app's preview drew a frame late ("updateTexImage timeout"), the adapter's request for one
    more buffer was refused by cameraserver ("request too much buffers for stream 0: at HAL:
    9 + requesting: 1 > max: 9"). The adapter then failed the core's request, and cameraserver
    treats a failed request as a device error, so the app closed and reopened the camera.
    `fetchBuffers` now waits for the HAL to give a buffer back and asks again, for up to 1 s
    (`kFetchWait`; woken by every result that returns buffers), as a framework blocks on
    dequeueBuffer. Bind-mount test: 2+ minutes of 60 fps preview without a drop, every refusal
    resolved after one retry.
    4K at 60 fps records too (`VID_20261206_173450`, 3840x2160 HEVC at ~48 Mb/s, 28 s, 1553
    frames, right colors). It averaged 55 fps: 11 frames were dropped by the ISP (ERROR_REQUEST
    after FLITE dequeue errors) and about 90 more gaps of one or two frames, more of them in the
    second half, with the phone charging and its thermal zones at 84-90 °C.
    Still open: the 4K60 frame drops; whether the 60 fps recording
    stream (NV21M 0x11d, chosen by the HAL in this mode) needs the scaler's NV12M path (it does
    not go through the engine here).
## Stream configuration

`scripts/micam_stack.sh` writes our `mivivendorstreamconfig.json` and
`mivivendorstreamconfig_8g.json` from rodin's (comments stripped; `jq`):

- every mode keeps rodin's signature, camera user, vendor and mialgo op modes, roles, buffer and
  ZSL counts and feature mask, so the policy lookup (`MiviSettings::getStreamConfigInfo`) finds
  the same entries;
- in `StreamConfig`, the internal streams the core adds to the app's streams, only the formats
  the Samsung HAL produces stay: NV21 (17, rewritten to `YCbCr_420_888` 35), 33, 34 and 35. The
  MediaTek private formats `0x2201` (×18) and `0x201e` (×47), Y8 (×46),
  RAW16 (×17) and P010 (×6) are dropped;
- result: the photo modes keep one YUV ZSL queue per role (14 streams in 42 modes);
- the MediaTek private stream (`0x1000`) becomes 35 too: it is the realtime source (stream_prop
  17, `isPrivPreview`). The video modes carry it (and `0x2504` for 4K) without `stream_prop`,
  so it gets 17 there (06/12/2026: without it the realtime video session had no input).

The app's own streams go to the vendor as configured; third-party apps take the core's bypass
path (`VendorCameraSession::isAlgoStreamConfigMode` false), which does not read this file.
`mivistreamformat.json` and the graphs stay rodin's until step 5.

## Port module

`platforms/exynos990/port/vendor/Xiaomi MIVI camera` (priority 896, LineageOS base,
`ENABLED=false` until the app works on the device):

- `compile.sh` builds the adapter against the port and installs `scripts/micam_stack.sh`'s tree
  (vendor and odm, 66 MB, 44 rodin libraries) with `vendor/etc/hyos_micam/` (origin, NOTICE, the
  list of the Xiaomi files); the stack carries rodin's memcpy plugin patched to call the
  service's scaler (eighth series). It needs the rodin blobs (since 06/12/2026 the `blobs/rodin` recipe, `BLOBS=rodin`,
  fetched into out/blobs/rodin by `scripts/blobs.sh`: docs/blobs.md; before, the full rodin
  extraction) and the sources of `scripts/micam_adapter_build.sh`. The image also carries the
  recipe as `vendor/etc/hyos_micam/rodin-blob.conf`. A rodin library already in the port is still shipped when it
  is byte-identical to rodin's (an earlier run of the module).
- `remove.txt` drops the LineageOS Samsung provider's rc and VINTF fragment; the binary stays.
- `etc/init/hyos990-micam.rc`: `vendor.camera.provider` (same service name) runs
  `hyos_micam_service` as cameraserver with rodin's groups, I/O priority and task profiles;
  `/data/vendor/camera/offlinelog` is created and the directory relabeled.
- `etc/vintf/manifest/hyos990-micam.xml`: `ICameraProvider/internal/0` (AIDL V2) and
  `IBGService/default`.
- SELinux (`apply.sh`): the service runs as `hal_camera_default`, the domain of the provider it
  replaces. Added: `hyos_micam_bgservice` for `IBGService` (find for platform_app, priv_app,
  their Android 17 `_36` domains and system_app, binder and fds both ways), `hyos_micam_data_file` for `/data/vendor/camera`, and
  `persist.vendor.cameraid.` as `vendor_camera_prop`. Checked with `secilc` on the port policy
  (system, system_ext, product, vendor, odm); the real denials come with the first boot.

## Plan

1. (built 04/12/2026) ABI headers for the interfaces and structures above, checked against both
   adapters.
2. (built and tested on the device 04/12/2026) Null adapter + service: zero cameras; proves the MIVI
   stack loads on the device (linker namespaces, SELinux, `IBGService` registration, the 60
   rodin libraries).
3. (built and tested on the device 04/12/2026) Provider/device pass-through: camera list and characteristics from the Samsung HAL3 module
   (`MetaImplBase` on AOSP `camera_metadata`).
4. (built and tested on the device 04/12/2026 with the probe) Session pass-through: configure, requests, results
   and buffers. Preview in the app needs more than the sessions:
   - our own `mivivendorstreamconfig.json`, because rodin's asks the vendor for MTK private
     formats (`0x2201`, `0x1000`, `0x201e`) next to RAW16, NV21 and Y8 for every mode, which
     the Samsung HAL does not take;
   - the port module (VINTF entry, init service, SELinux, the LineageOS provider disabled).

   Both are done (sections "Stream configuration" and "Port module"); the app showed the
   preview and took a photo with the test kit.
   Since 06/12/2026 the app's preview, its YUV stream and the photo (software JPEG, right colors)
   run through MIVI with the port module (Device results, seventh and eighth series).
5. (in progress 05/12/2026: our `libmialgoengine_custom.so`, the CPU-only plugins and ZSL
   selectors, the graphs with bypassed nodes, HAL buffer management and the session tags are
   done; the preview needs the mapper fix and a preview graph for the streaming darkroom,
   see "Device results", fifth series) Snapshot through `libmialgoengine` with the portable plugins; `xiaomi.*` tag translation from
   the Samsung results. Our own `mivivendorstreamconfig.json`, `mivistreamformat.json` and
   YUV-only graphs; our own `libmialgoengine_custom.so` (no-op pruning, AHardwareBuffer and
   DMA-BUF allocator), `hwjpeg` (Exynos `libhwjpeg`) and pass-through `hwhalproc`/`hwproc`
   plugins (modelled on rodin's `memcpy` plugin).
6. Lens configuration (SAT JSON, platform info) for the S20+; tele through the Samsung seamless
   zoom camera.
7. Later, optional: a RAW → YUV step so the RAW plugins (RAW HDR, super night, SR) can run.

Step 5, post-processing (started 06/12/2026). The photo graph of the rear main camera is
`FrontSingleSnapshot` (MFNR photographer, 6 frames on SourceBuffer port 3). In rodin it runs
RAW HDR → Raw2Yuv → BSS + MFNR (`hwproc`, MediaTek ISP) → portrait repair (APU) → skin →
flip → scale (`hwproc`) → filter → effect → watermark → JPEG (`hwjpeg`, MediaTek, or
`swjpegencode`) → Ultra HDR gain map (`gainmap`, `gainmapPostProc`, `jpegrAggr`) → HEIF. rodin
plugins by dependency closure (llvm-readelf, port libraries excluded):

- no MediaTek library: `filter`, `watermarkV2` (GLES), `gainmap`, `gainmapPostProc`,
  `jpegrAggr`, `heifedit`, `depurple` (Morpho);
- `libmtkcam_*` utility libraries (metadata, logging): `skinbeautifier`, `beautydeformation`,
  `ldc`, `miaideblur`, `sranchor` (OpenCL); `miaiie` also needs the APU (`libneuron_runtime`);
- MediaTek hardware: `hwproc`, `hwjpeg`, `hwhalproc`, `hwstream`; APU: `portraitrepair`; RAW:
  `arcrawhdr`, `arcsoftsr`, `rawhdranchor`, `rawsuperlight_*`.

Order of work:

1. (flashed 06/12/2026, test pending) `filter` and `watermarkV2` in the stack. The gain map
   branch needs the RAW HDR output, so `scripts/micam_graphs.pl` cuts it when the GainMap node
   is missing (before, the bypass sent the whole image through flip and effect a second time
   into the watermark's gain map input). The photo graph is now source port 3 → flip → filter →
   effect → watermark → `swjpegencode` → sink.
   Watermark test (06/12/2026, runs `20261206T144132Z`, `20261206T144540Z`): with the watermark
   on, the app sends `com.xiaomi.mivi2.watermark` (the layout JSON as bytes) and
   `com.xiaomi.mivi2.watermarkType` (1310720), but the plugin read `type:0 enable:0`:
   `tools/app_tag_types.pl` printed `?` for keys declared with a primitive class
   (`Integer.TYPE`), and those became `byte` in `hyos_micam.conf`. The tool now reads them;
   only `watermarkType` and `renderType` were wrong, both now `int32`. With the fixed file
   (bind mount) the plugin is enabled, then fails: it reads the frame layout from
   `/data/vendor/camera/watermarks/classic/<id>/mivi_<n>.json`, which the app writes through
   the Xiaomi `vendor.xiaomi.hardware.misys.common.IMiSysImpl/default` service (V3, served
   by rodin's `hypsys_vendor`; `IsExists`, `MiSysCreateFolder`, `MiSysWriteBuffer`,
   `MiSysReadBuffer`, `EraseFileOrDirectory`, `DirListFiles`), absent here (`system_app`
   looks it up too). The node error left a 1598x1080 photo, so the fixed `hyos_micam.conf`
   is not on the device yet: with `byte` the watermark is ignored and photos stay right.
   Then (owner's decision: a service restricted to the camera directories) our
   `hyos_misys_service` (`service/misys_service.cpp`, `service/misys_files.cpp`, host test
   `tests/misys_files_test.cpp`): a stable AIDL V3 `IMiSysImpl/default` (interface hash
   `89ea0007…` from rodin's NDK library, VINTF-stable binder) written on the binder NDK with
   the app's transaction codes. It serves only the file calls (`IsExists`, `MiSysCreateFolder`,
   `MiSysCreateFolderMode`, `MiSysWriteBuffer`, `WriteToFile`, `MiSysReadBuffer`,
   `EraseFileOrDirectory`, `DirListFiles`, `GetFileSize`) below `/data/vendor/camera`: the
   directory path is resolved and must be the root or below it, the name is one component, the
   last component is never followed (`O_NOFOLLOW`, `AT_SYMLINK_NOFOLLOW`), and the root itself,
   named from its parent (the app first checks `/data/vendor` + `camera`), is accepted by
   `IsExists` and `MiSysCreateFolder` only. The app writes the layouts with `WriteToFile` (an
   `Ashmem`: a shared memory `ParcelFileDescriptor` and its size, mapped read-only). It runs in
   the provider's domain (`hal_camera_default`, user `cameraserver`), which already owns
   `/data/vendor/camera`; its service type `hyos_misys_service` is found by the app domains
   (platform_app, priv_app, system_app and their `_36` variants). `cameraserver` and the Xiaomi
   `hypsys_ssi_default` also look it up and stay denied. Device runs `20261206T150741Z` to
   `20261206T151554Z`: the layouts written (`watermarks/classic/17/mivi_3..6.json`), the plugin
   reads them; the photo then came out sheared: the watermark sizes only its main output (port
   0, Gralloc, which feeds the MediaTek `hwjpeg` in rodin) for the frame (4464x3024 from
   4032x3024), and our graphs fed `swjpegencode` from its second output (port 1, a 4032x3024
   buffer). `scripts/micam_graphs.pl` now gives `swjpegencode` the port the source fed the
   missing `hwjpeg` from (10 snapshot graphs). Run `20261206T151800Z` (bind mount): photo
   4464x3024 with the frame watermark (model, exposure, date, location). Vendor `c5eb79f2…` and
   odm `e22adb19…` flashed.
2. Our own `com.xiaomi.plugin.hwproc` (CPU): started on 08/12/2026 for the photo quality (the
   owner found the single-frame photos noisy), built and tested on the host, **not yet run on the
   device**. See "hwproc plugin (CPU MFNR)" below. Yuv2YuvScale and Raw2Yuv stay bypassed (the
   memcpy scaler and the YUV source cover them).
3. `hwjpeg` on the Exynos `libhwjpeg` (hardware JPEG, faster than `swjpegencode`).
4. The `libmtkcam_*` plugins (skin beauty, LDC for the ultra wide), if those utility libraries
   load without the MediaTek HAL.

### hwproc plugin (CPU MFNR)

`modules/exynos990/micam_adapter/plugins/hwproc/` (08/12/2026): `com.xiaomi.plugin.hwproc.so`,
built by `scripts/micam_adapter_build.sh` (CMake target `hwproc_plugin`, `-O3`, exports
`miviconnect` only, links rodin's `libcom.xiaomi.pluginutils.so` for `ProviderManager::add` and
the provider constants) and published as `odm/lib64/camera/plugins/capture/` in the adapter
result; `scripts/micam_stack.sh` installs it before the graphs are rewritten.

- **ABI** (`plugin.cpp`): the PluginWraper vtable in slot order (rodin's memcpy plugin as the
  model: slots 2 to 21), the 88-byte `MiaNodeInterface` at +8 like rodin's 96-byte objects, the
  provider (destructors, `PLUMA_INTERFACE_VERSION`, `PLUMA_PROVIDER_TYPE`, `create`, name),
  `ProcessRequestInfo` input/output `std::map<uint32_t, std::vector<ImageParams>>` and the
  224-byte `ImageParams` (format@0, width@4, height@8, stride@40, scanline@44, planes@96,
  fds@100, addresses@112).
- **Frames:** it merges whatever one call brings (port 3 first). If the engine sends the burst one
  frame per call without an output, it keeps copies until the call with the output (up to 16).
  On the device (08/12/2026) the engine hands all six frames in one call (`HyosHwproc` logs
  every request with ports, formats, sizes and strides).
- **Merge** (`mfnr.cpp`, NV21/NV12, 8-bit):
  - BSS: Laplacian energy of the 1/4 luma, central 80 %; the sharpest frame is the reference.
  - Global alignment: ±6 px at 1/16 scale, refined ±3 px at 1/4.
  - Per 64×64 tile: ±2 px at 1/4, then ±3 px at full resolution.
  - Noise per brightness bin: robust median of the 2×2 block differences, capped at twice the
    global value, so a bin filled by a moving object keeps the ghost rejection.
  - Weight per 2×2 block: 1 below 1.5σ+1, 0 above 4σ+2, linear between. Chroma follows the
    luma weight with half the offset.
  - Runs on 8 threads (the full-resolution alignment and the merge on the GPU since 23/12: "MFNR on the GPU"
    below). Frames under 256 px, with odd sizes or with different sizes are refused,
    and the first frame is copied instead.
- **Output:** always written in the input's chroma order, whatever the output port format
  (`0x11` or `0x21` on the device). Before the plugin, the same `0x23` frames reached the filter,
  watermark and swjpegencode nodes unchanged, with the right colors. A swap for an NV21 output
  port (first device version) swapped red and blue in the photos (owner's tests, 08/12/2026).
- **Dump:** with `/data/vendor/camera/hyos_hwproc_dump` present, the input and output frames go to
  `/data/vendor/camera/hwproc/<time>_in<i>_<w>x<h>.nv21`. `mfnr_test DUMP...` (the host test
  binary, `out/micam-adapter/<device>/mfnr_test`) merges such dumps off the device to tune
  parameters.
- **Graphs** (`scripts/micam_graphs.pl`): of the hwproc nodes only the `Mfnr*` nodes that read
  port 3 stay, with their port-3 input alone (rodin's port 0 is the RAW anchor from Raw2Yuv; a node
  with two fed inputs waits for both). The other hwproc nodes (Raw2Yuv*, Raw2Raw*, Bss*,
  Yuv2Yuv*, Rgb*) and the Mfnr nodes without port 3 (dual bokeh, the second SuperHD stage) are
  bypassed as before. In those graphs the P010 port formats become `YUV420_NV21`. Ten snapshot
  graphs change. FrontSingleSnapshot becomes `SourceBuffer:3 → virtualInstanceBssToGainmap →
  MfnrInstance:3 → Swflip → Filter → MovieEffect → Watermark → swjpegencode → sink`. Rear photos
  run SatSnapshot (the same chain without Swflip). A graph with a kept MFNR node follows its
  paths from SourceBuffer port 3 as well as port 0, so the swjpegencode preference of the hwjpeg
  bypass holds. Preview, video and dual bokeh graphs are byte-identical to the ones without the plugin.
- **Host test** (`tests/mfnr_test.cpp`, run by the build): a synthetic 1024×768 burst of six
  frames shifted by up to 12 px, with noise σ 8, one blurred frame and an object present in one
  frame only. Results:
  - BSS avoids the blurred frame and the offsets are found.
  - Gain +5.7 to +5.8 dB PSNR (30.0 → 35.8 dB).
  - The object stays whole when it is in the reference, and leaves no ghost (mean error 3.0) when
    it is in another frame.
  - About 40 ms on the PC.
- **Device run** (08/12/2026, bind-mount kit over the installed 0.2.9; logs and dumps in
  `out/logs/hwproc-20261208/`):
  - Rear (SatSnapshot) and ultra-wide (0.6x): six `0x23` 4032×3024 frames (stride 4032, two
    planes) in one call. The output port is `0x21` (one plane, scanline 3072) or `0x11`. The front
    (FrontSingleSnapshot) gets six 3648×2736 frames and a `0x11` output.
  - Colors: the first version swapped the chroma for the `0x11` output port, and the photos had
    red and blue swapped (the owner saw it). In the dumps, the output chroma was the input's with
    U and V exchanged (byte shift ±1 matches, 0.5 mean difference). Without the swap, the photos
    have the right colors (white screen, green plants, natural skin).
  - Merge time: 340 to 560 ms on the phone. The global offsets were 0 (phone on a stand). The
    noise per bin reached the 2× cap in most bins of a dark room (6.7 to 7.4).
  - Low-light result (dark room, screen light): the luma noise of the reference frame is mostly
    gone and the key labels of a keyboard stay sharp. A hand that moved slightly shows no ghost.
  - First run: the SatSnapshot photo was saved as raw YUV (19.9 MB, not a JPEG). Keeping only the
    port-3 input of the MFNR node left no path from SourceBuffer port 0 past it. The hwjpeg bypass
    then lost its swjpegencode preference, and the watermark output went straight to the BLOB
    sink. `micam_graphs.pl` now also follows paths from port 3 when a graph keeps an MFNR node.
    All ten changed graphs end in `swjpegencode`, and the other graphs are byte-identical.

### Front photos and the conflicting device list (08/12/2026)

- **Symptom:** a front photo saves no full-size image. The MIVI JPEG (3648×2736) reaches the app,
  and the app hands it to mock camera 3 to post-process it (beauty). Opening mock camera 3 fails
  with `CameraService::connect X ... rejected (existing client(s) with higher priority)` and
  `MockCameraImageReceiver-3: onError ... error:2`. Only a preview-size picture (~150 KB) is saved
  later, when the lens changes. This also happens without the hwproc plugin (installed 0.2.9).
- **Cause:** `dumpsys media.camera` shows that the front camera declares conflicting devices
  `{2, 20, 21, 22, 23, 3, 4, 40, 5, 50, 51, 52, 80}`. These are the Samsung HAL's own camera ids,
  copied by the adapter from `camera_info.conflicting_devices`. On our provider, ids 3 and 4 are
  the MIVI core's mock cameras.
- **Fix:** `src/provider.cpp` (`addCamera`) keeps only the conflicting ids of cameras the adapter
  hands over (`hyos_micam.conf`) and logs how many it dropped (8, 12 and 11 for cameras 0, 1
  and 2).
- **Checked on the device** (bind mount of the new `libmicamera_adapter.so`): mock camera 3 opens,
  and the front photo is saved at 3648×2736 (2.3 MB) through the MFNR.
- **0.6x:** the same session switches to the ultra-wide (camera 2, role 21) from the zoom bar. It
  shows the preview and saves a 4032×3024 photo through the MFNR. The "0.6x dead" report of
  06/12 does not reproduce here.

Photo capture (05/12/2026, 05:25–05:38; logs in `out/micam-adapter/y2slte/test-logs/20261205T082532Z`
and `20261205T083834Z-interrompido`):

- The shutter turns into a real still capture (`isStillCapture 1`, ZSL on). In the first run the
  service aborted in `ZSLProcessor::buildInitialZSLContext` → `CameraManager::getCameraDevice`
  ("map::at: key not found"). The id is `[[Photographer+384]+32]`, and it is -1 (the policy logs
  `mRequestMasterId:-1`). A photo saved by the app after that abort (preview size, swapped
  colors) did not come from the MIVI post-processing.
- `service/camera_manager_test.cpp` (test only) interposes `getCameraDevice` (the core calls it
  through its PLT): it logs the ids and answers for camera 0 when the real call throws. With it the
  capture goes on, but the ZSL processor cannot find the frame's metadata: the metadata target
  manager is keyed by id 255 (`TBM_Session_Meta_id[255]`, the "roleId 255" of
  `getCurrenRoleConfigInfo` at configuration). The capture times out ("fail to wait target"), the
  internal snapshot pool (30 buffers) fills, later requests fail and the app freezes.
- Cause: the core does not know which camera/role produced a frame. The MediaTek HAL reports it in
  the results; the Samsung HAL does not and the adapter does not translate it yet. Next: find the
  role/master camera id the core reads (request and result metadata) and fill it in the adapter
  (plan step 5, `xiaomi.*` result tags).
- The kit restores the LineageOS provider only at its end: an interrupted host command leaves the
  test running on the phone (the camera then cannot connect until it ends or is cleaned up).

Capture chain review without the phone (05/12/2026, from the logs above and the binaries):

- Master camera: `DeviceSessionPolicy::setMasterCameraID` takes `getMasterId()`
  (`libcom.xiaomi.attribute.so`, a store only the policy writes) and, when it is -1, the last
  master of the vendor results (`[policy+1464]`), set by `updateFlashStatus` from
  `android.logicalMultiCamera.activePhysicalId` (string, `atoi`). The adapter now adds that key
  with the camera id to every result that lacks it (`resultCopy` in `src/session.cpp`). Not tested
  on the device yet.
- ZSL frame check (`com.xiaomi.zsl.default.so`, `ZSLSelectorDefault::checkFrame` → `isQualify`):
  quick snapshot, EV (`android.control.aeExposureCompensation`), `afMode`, `afState`,
  `lens.state`, `aeState`, the desired sensor mode (`com.xiaomi.ext.control.policy.sensorMode`,
  `com.xiaomi.camera.sensorpolicy.mask`). All AOSP keys come from the Samsung HAL; the frames of the
  dark-room run were rejected (likely AE/AF not stable) and the core fell back, by design, to six
  new (non-ZSL, MFNR) captures. Those need snapshot buffers.
- Snapshot pool: at the capture all 30 buffers of the internal snapshot stream 65538 were busy,
  nine of them old ids (0, 1, 3, 5, 7, 9, 11, 13, 25) — the Samsung HAL declares `max 9` for the
  stream. The adapter's progress lines now print the buffers it holds per stream ("held"), to see
  whether the HAL keeps nine or the adapter loses returns.
- Graphs: the bypass rule now joins each output port with the input of the same port (else port 0,
  else any input). Port 0 only had left the video graphs (RearSimpleVideo, Cinematics, NightVideo,
  HDR10Video, SuperEISVideo...) with no path to a sink. RAW port formats left by the bypass
  (rodin's captures start from RAW and a MediaTek Raw2Yuv node) become `YUV420_NV21`, the byte
  order the Samsung HAL delivers. Two `YUV420_NV12` links remain in FrontSimpleVideo: the video
  path will likely need the chroma order handled (open).
- Full-size photo delivery: the app sets the YUV preview-size stream (1440x1080) and expects the
  4032x3024 photo through `IBGService` (MIVI background service). In the test kit it cannot
  register (not in the VINTF manifest servicemanager reads; no SELinux context), so the photo
  cannot reach the app that way; the port module declares it. The module now also lets
  system_server and the camera clients (cameraserver) find it, as rodin's policy does
  (`apply.sh`; checked with secilc on a copy of the port policy).
- Orientation: the "180°" preview matches the photo of the same scene; it was the phone's
  placement, not a pipeline rotation.
- JPEG in the photo graphs (05/12/2026, evening): every rodin photo graph ends in JPEG, with
  `hwjpeg` (MediaTek, missing) on port 0 and `swjpegencode` (installed) on port 1 both feeding
  `jpegrAggr`. Following port 0 dropped `swjpegencode` and sent raw YUV to the sink.
  `swjpegencode` takes NV21 (17), YCbCr_420_888 (35) or 0x5659 input, is always enabled, and
  aborts the process when its output is not BLOB (33). `scripts/micam_graphs.pl` now prefers, for
  each bypassed output, an input from a node that stays and that `SourceBuffer` port 0 reaches,
  then a reached bypassed node, then the port order. Every photo graph is now source port 0 → … →
  `swjpegencode` → sink; preview and video graphs did not change. TpSnapshotJpeg (third-party
  JPEG) only had `hwjpeg` and still has no encoder.
- Source ports: the core numbers the engine input ports by the format list of
  `mivistreamformat.json` (`PhgStreamFormat`/`PrevStreamFormat`); ours has one format per entry,
  so only port 0 receives images. rodin's SatSnapshot also read port 3 (P010, BSS); the graph
  rewrite counts port-3 paths as dead (per-port reachability, because rodin's Idle and MFNR nodes
  carry port 0 and port 3 apart). NormalPreview and RearHighResolutionInlineVideo still read
  port 1; they are not used today.
- Photo sink: the app's snapshot stream is 1440x1080, format 35, JFIF dataspace (stream 1 of the
  05:25 run). `PostProcessor::getBuffer` requests a buffer of that stream and, when it cannot hold
  the JPEG ("App buffer is not enough"), notifies the app through `IBGService` and waits, ending in
  "snapshot: get_buffer_timeout" without it. So the full-size photo can only be tested with the
  port module; with the kit the capture is expected to stop at `getBuffer`.

## Buffers asked from the core go back on a failed request (14/12/2026)

With HAL buffer management the core counts every buffer it hands through `requestStreamBuffers`
as held by the HAL until it comes back in a result or through `returnStreamBuffers`. `processOne`
gave back only the companion buffers when a request failed before or in
`process_capture_request`, so each failed request kept up to two of the core's stream buffers for
good, also after the session closed: 2.1 GB of 4032x3024 buffers in the service after a day of
failing rear camera sessions, the phone swapping. `processOne` now returns them with the
companions (`giveBack`) on every failure path, and a second fetch that succeeds (it was only meant
to log the refusal) is used instead of dropped.

## The gralloc4 vendor (bases 0.4.0, 22/12/2026)

The LineageOS 24.0 nightly of 19/12/2026 (branch `bases-0.4.0`, `docs/lineage-base.md`) has no gralloc module: allocator and
mapper are HIDL 4.0 (Arm mali_gralloc over ION). Three things of the camera depended on the old vendor:

- **The buffer import** (`src/gralloc.cpp`) went straight to the gralloc1 module (`gralloc.universal990`). Without a module it
  now imports through the process's `GraphicBufferMapper` (rodin's libui in `hyos_micam_service`), the singleton the core uses:
  `importBufferNoValidate` and `freeBuffer`, the instance taken from libui's exported `Singleton<GraphicBufferMapper>::sLock` and
  `sInstance` (constructed there if still null, as the inline `getInstance()` does). rodin's libui (Android 16) has no API level
  gate on the HIDL mappers (no `cmp #35` site) and picks its `Gralloc4Mapper` when no AIDL allocator is declared: the mapper 4.0
  the Samsung HAL and the LineageOS provider use. With a gralloc module the old path is unchanged.
- **The answers of the compat Stable-C mapper** (`vendor/AIDL graphics`, not installed on this vendor): the core
  (`libmicamera_hal_core`) and the engine (`libcom.xiaomi.grallocutils`, `GrallocUtils`) call `GraphicBufferMapper`
  `getAllocationSize`, `getWidth`, `getHeight`, `getPlaneLayouts` and `lock`/`unlock`, often on raw handles; the Arm mapper refuses
  any buffer it did not import. `service/mapper_compat.cpp` defines these six entry points in the executable, exported like
  `SetTaskProfiles`, so every MIVI library binds to them: `getAllocationSize` answers the size of the DMA-BUF in `data[0]` (the
  buffer the engine maps; the luma of an NV12M recording buffer); the others answer libui's result, or the same call on a
  temporary import when the mapper refuses the handle (a lock keeps its import until the unlock).
- **The NV12M chroma** of the recording buffers (`src/record_format.cpp`): `getAllocationSize` of a handle with three or more fds
  whose second DMA-BUF is larger than the 4 KiB metadata and not larger than the first keeps a duplicate of it under the luma
  DMA-BUF's name, and the service exports `hyos_mapper_nv12m_chroma` (the entry point the compat mapper had), which
  `service/scaler.cpp` now calls directly.

Built and audited (`scripts/micam_adapter_build.sh y2slte`: host tests, static audit; the service exports the six entry points and
`hyos_mapper_nv12m_chroma`, the adapter's NEEDED did not change). Not tested on a device: the import on the mapper 4.0, the
engine's mappings (whether `data[0]` is still the image fd of the Arm handle), the recording with the Exynos Codec2 encoders
(NV12M input) and the photo frame helpers (`swapChroma`, `copyFrame`: chroma right after the luma in `data[0]`).

On the device (0.4.0, 22/12) the camera did not open at all: the MIVI core (`mihal::MiGrallocMapper::loadMapperHandle`)
waits in `AServiceManager_waitForService` for the AIDL allocator, which a gralloc4 vendor without the chain does not have,
and cameraserver kept 0 cameras. Since 23/12 (0.4.1) `vendor/AIDL graphics` installs the chain over the HIDL gralloc 4.0
(`docs/aidl-graphics.md`, "The chain over gralloc 4"): the core finds the allocator and loads `mapper.exynos990_compat.so`,
and rodin's libui in the service uses Gralloc5 with the same mapper. The service's own entry points stay: they call libui,
whichever mapper it uses. To check tonight: `dumpsys media.camera | grep -c 'Device '` (the three cameras plus the two core
mock cameras), then preview, photo and video in the app with `logcat -s HyosMicamAdapter HyosMapper4 HyosAllocator4`.

On the device with 0.4.1 (23/12): cameraserver listed 6 cameras, but the preview was dead and no photo was saved. Three
causes, fixed in that order and tested with bind mounts (adapter and service, not yet in an image):

- **The import went to the wrong module.** The 19/12 vendor does have a gralloc module: AOSP's framebuffer gralloc0
  (`gralloc.default.so`), which `hw_get_module` falls back to after `gralloc.exynos990`/`gralloc.universal990`. It registers
  only its own handles, so every buffer failed (`importBuffer: -22`) and no request reached the Samsung HAL. `src/gralloc.cpp`
  skips that module (name "Graphics Memory Allocator Module", author "The Android Open Source Project", API 0.x).
- **libui was not reachable from the adapter.** Without a module the adapter fell to the libui path, but
  `dlsym(RTLD_DEFAULT, GraphicBufferMapper::GraphicBufferMapper())` found nothing although the service links rodin's libui
  ("no libui mapper either"; cause not closed). The adapter now imports through the vendor's Stable-C mapper itself
  (`/vendor/lib64/hw/mapper.*.so`, `AIMapper_loadIMapper`, `v5.importBuffer`/`freeBuffer`), which is where libui's Gralloc5
  path would end anyway; libui stays as the fallback. The preview then ran at ~30 fps.
- **The engine could not allocate.** The photo stopped in the MFNR node: `MiaBufferManager::allocateIonBuffer` ->
  `ionMemAlloc` -> `DmabufHeapAllocSystem() failed` ("Could not open DMA-BUF heap named: system"), `GetOutputError`,
  `onCaptureFailed`, and the app deleted the file. The kernel has no `/dev/dma_heap`, and the `libdmabufheap` of the 19/12
  vendor (and of the system) no longer falls back to the legacy ION (no `/dev/ion` in it; the 21/11 vendor's did, which is how
  the ArcSoft test of `docs/micam-raw-plugins.md` got its "system" buffers). `service/dmabufheap_compat.cpp` defines
  `DmabufHeapAllocSystem` and `DmabufHeapAlloc` in the executable (exported like the `jpeg_*` entry points): the vendor's
  function first, then an allocation from the ION system heap (`ION_IOC_HEAP_QUERY`, `ion_system_heap` id 0; cached when the
  CPU accesses it). The photo then saved (4032x3024, JPEG on the SMFC in 203 ms).
- A bind-mounted executable must come from a mount without `nosuid` (here a tmpfs at `/mnt/hyos_kit`): from `/data`, init's
  transition to `hal_camera_default` is denied (`nosuid_transition`) and the service does not start.
- The photo took 5.1 s in the engine: 4.5 s of it in the MFNR on the GPU (3.4 s merge plus 0.8 s OpenCL start; the CPU path took
  0.5 s in `hyos_mfnr`), and a leftover `/data/vendor/camera/hyos_hwproc_dump` (08/12) made `hwproc` write every input and output
  frame to `/data/vendor/camera/hwproc/` (1.6 GB there); the trigger was removed.

## MPP and the Exynos image blocks (research, 23/12/2026)

The owner asked about "MPP", which Samsung's stack uses to keep image work off the CPU. Findings (no code changed):

- **What MPP is.** In the Exynos hardware composer, `ExynosMPP` is the class for every block that can take a layer: the
  display's DPP channels and the memory-to-memory blocks G2D and MSCL. The M2M blocks are driven through `libacryl`
  (open source, LineageOS `android_hardware_samsung_slsi-linaro_graphics`, `base/libacryl`, fetched at lineage-24.0
  `147cc64` into `out/analysis/libacryl-src/`). ShitStockModOrSomething's graphics module (`platform/exynos990/patches/
  graphics_aidl`, docs `HIDL_CAMERA_DELIVERY_CROSSCHECK_20261025.md` §9-10) measured its Composer3 bridge spending 90% of a
  core converting the camera's NV21 preview to RGBA and planned to hand that layer to the MPP (G2D) instead.
- **On the S20+ (0.4.1):** `/dev/fimg2d` (G2D, 0666), `/dev/video50` (`exynos5-scaler:m2m`, the MSCL we drive),
  `/dev/video12` (`exynos-jpeg`, SMFC), `/dev/video155` (`camerapp-gdc:m2m`, distortion correction), the MFC nodes, and
  the ISP's MCSC (`exynos-is-m0s`/`m1s` inputs, `m0p`-`m5p` six outputs). The vendor has `libacryl.so`, `libexynosscaler.so`
  and `libcsc.so`.
- **G2D** (kernel `drivers/gpu/exynos/g2d`, uapi `g2d_uapi.h`: `G2D_IOC_PROCESS` with per-layer register values, DMA-BUF
  layers, fences): NV12/NV21/NV16/YUYV/P010 and RGB, scaling, 90° rotation and flips (`ROTATE` register), blending,
  colour fill. It composes in RGB: `libacryl` (`acrylic_g2d9810.cpp`, `CSCMatrixWriter`) programs a YCbCr->sRGB matrix for
  every YUV source and an sRGB->YCbCr matrix for a YUV target, so a YUV copy, swap or mirror on the G2D changes luma and
  chroma (worse than the MSCL, which only rounds the chroma at 1:1). Its place is YUV->RGB, rotation and overlays (the
  watermark), not exact photo copies.
- **How Samsung keeps it off the CPU:** the ISP's MCSC writes every output the HAL needs in the capture pipeline itself (the
  HAL logs `MCSC_PREVIEW`, `MCSC_PREVIEW_CALLBACK`, `REPROCESSING_MCSC_CAPTURE_MAIN`/`YUV_1`/`YUV_2`/`THUMBNAIL`): size,
  crop, format and flip, so no M2M pass is needed. `libexynoscamera3.so` has `m_updateMcscFlip`/`_CID_HFLIP`, and the
  front camera (HAL 1) declares `samsung.android.scaler.flipAvailableModes` (0x80040000) with the request tag
  `samsung.android.scaler.flipMode` (0x80040001); the Xiaomi app asks for its mirror with `xiaomi.flip.enabled`
  (0x809b0000).
- **What that means for our CPU/M2M steps:** the front mirror can be asked of the ISP (translate `xiaomi.flip.enabled` to
  `flipMode` in the adapter, then swflip has nothing left to do); the NV21->NV12 swap disappears if the HAL can be made to
  write NV12 into the photo buffers (MCSC supports both orders; to test which stream format the HAL maps to NV12); the
  copies between photo nodes are pass-throughs that the engine's pruner (`nodeBypassRuleSelect`, returning 0 today) can
  bypass, so no copy at all; preview scaling already runs on the MSCL (fine there, the chroma rounding does not matter);
  the MFNR has no fixed-function block outside the ISP and stays CPU or GPU. Nothing of this is implemented yet.
- **The ISP mirror, tested (23/12/2026).** `hyos_micam_probe` gained `--flip N`, `--flipat N` and `--flipmode M` (flipMode
  in the requests, switched inside one session so both dumped frames show the same scene; run from `/vendor/bin/hw` in a
  private mount namespace with an overlay holding the probe and the current adapter, as the test kit does: from
  `/data/local/tmp` the system linker namespace hides the HAL). The HAL takes the tag (`translateVendorScalerControlData`
  logs `SAMSUNG_ANDROID_SCALER_FLIP_MODE(1)`) and reads its first byte: 1 horizontal, 2 vertical, 3 both, in sensor axes
  (tables at 0xd4474/0xd3ecc of `libexynoscamera3.so`; it declares only [0 1]), stored as configuration values 9 and 10.
  But no frame of the front camera changed, on a CPU YUV stream or an app-like preview stream, with modes 1 or 2, switched
  on or off mid-session (luma correlation with the frame before the switch 0.994-0.997 every time). The reason is in
  `m_updateMcscFlip` (0x2347e8): on preview frames it flips only the port of HAL stream type 2 (`VIDEO` in the Samsung
  enumeration; type 1 with the video-priority flag, none in the "one port" modes), then, only without reprocessing snapshot,
  ports 3/4 and the `CALLBACK_STALL` stream (type 7); on the reprocessing capture (`m_captureFrameHandler`) it flips every
  MCSC port. Samsung mirrors the recording and the reprocessed JPEG, not the preview. The MIVI photo uses neither: its
  frames are ZSL frames of the continuous YUV stream, and the adapter sends STILL_CAPTURE as PREVIEW to avoid the
  reprocessing stall. Using the ISP mirror therefore needs the Samsung reprocessing capture for front photos, or the photo
  YUV stream configured as the HAL's video stream (then the preview derived from it needs the opposite flip, free in the
  MSCL scaling pass); not done.
- **Both ways tested the same day (owner chose the reprocessing first).** Reprocessing: with the adapter's test switch
  `/data/vendor/camera/hyos_still_reprocess` (the STILL_CAPTURE intent is kept instead of sent as PREVIEW) and
  `hyos_micam_probe --flip M --stillat 25` on the front camera, the reprocessed request came back in ~540 ms, but its YUV
  frame was not mirrored with flipMode 1, 2 or 3 (correlation 0.987-0.996 with a normal frame): the Samsung mirror of a
  capture goes through its JPEG path ("You need to set V4L2_CID_HFLIP on jpegReprocessingFrameFactory"), not the YUV
  outputs the MIVI pipeline takes. Video stream: `--video 1` (IMPLEMENTATION_DEFINED, video encoder usage, the HAL's
  type 2) with flipMode 2 from request 30 mirrored the frames within the session (correlation 0.998 with the earlier
  frame flipped top-bottom, i.e. the user's left-right in portrait on the sideways front sensor). So the MCSC mirror works,
  per request and at no cost, but only on the HAL's video stream: the remaining way is to configure the front photo YUV
  stream as that stream.
- **What that video stream is.** The front camera accepts it at full size (3648x2736). With IMPLEMENTATION_DEFINED the HAL
  picks format 0x11d, the Exynos multi-plane NV21 (luma and chroma in two DMA-BUFs); a YCbCr_420_888 stream with the same
  video usage (`--video 2`) is configured but aborts the HAL on the first buffer (`ServiceExynosCameraBufferManager::
  m_checkBufferInfo`: "Invalid Service Buffer!"). The MIVI core, engine and plugins work on single-buffer frames (chroma
  after the luma in `data[0]`), so with this stream the adapter would own the NV21M buffers and write every frame into
  the core's buffer in one MSCL pass (NV21M to NV12, which also does today's chroma swap of the photo frames). The stream is
  the continuous one (preview and ZSL), so that pass would run on every frame (about 10-15 ms of MSCL at 30 fps, no CPU)
  while the front camera's mirror is on, and the preview derived from it needs the opposite flip in its MSCL scaling. The
  video port also belongs to the recording, so this fits the photo modes only.

## Preview from the ISP (23/12/2026)

Every preview frame took two MSCL passes in `service/scaler.cpp` (the engine's memcpy nodes): the 12 MP YUV frame scaled to
the 1440x1080 virtual sink (~9 ms) and that copied 1:1 to the app's preview buffer (~8-10 ms). Meanwhile the Samsung MCSC
already wrote a 1440x1080 preview of the same request into the adapter's anchor stream (`addAnchor`, needed by the seamless
zoom camera), which the adapter dropped.

- `src/session.cpp`: for every core buffer of a request that carries an anchor buffer, the anchor and the frame are kept by
  the core buffer's DMA-BUF (`markAnchor`); the anchor counts once the HAL returned it with status OK and its release fence
  was consumed (`anchorBack`); the anchor buffers are mapped once per configuration (`mapAnchor`: luma and chroma from the
  mapper's PLANE_LAYOUTS through the Stable-C mapper, `yuvPlanesOf` in `src/gralloc.cpp`; on the device NV21 with the chroma
  in its own DMA-BUF, pitch 1440, because `AHardwareBuffer_lockPlanes` describes this format as one plane); a buffer being
  copied is pinned and not handed to the HAL; `takeAnchor` picks the free buffer used longest ago (taking the first free one
  reused a third of them before the copy). `hyos_micam_anchor_copy` (exported) copies the frame's anchor into the
  destination, on the MSCL (NV21M to NV21, 1:1) when the scaler describes the destination, on the CPU otherwise.
  `/data/vendor/camera/hyos_preview_scale` keeps the old scaling.
- `service/scaler.cpp`: a downscale of a whole frame tries `anchorCopy` before the MSCL scale.
- **DMA-BUF identity:** on this 4.19 kernel every DMA-BUF file shares one anonymous inode (`fstat` gave st_ino 8105 for all,
  `readlink` names them `anon_inode:dmabuf_ion-<n>`), so `inodeOf` now keys DMA-BUFs by that name. The fusion crop
  (`gCropByInode`) had the same flaw: every buffer got the last request's crop.
- Device (bind mounts, rear camera, 1440x1080 4:3): with the CPU copy 300 of 300 preview frames came from the anchor
  (none scaled), 4.8-7.6 ms per copy (the anchor buffers are not CPU-cached), and the remaining 1:1 MSCL pass fell to
  3.5-5 ms (no longer sharing the MSCL with the 12 MP scale). The owner then paused the tests because the phone was hot
  (CPU zones 79-84 °C, battery 52.7 °C after the camera tests of the day).
- MSCL copy, after the phone cooled (39-43 °C): 600 of 600 preview frames from the anchor, 3.5-3.9 ms per MSCL copy
  (NV21M to NV21), the 1:1 pass into the app buffer 3.2-4.1 ms, live preview with the right colors, no CPU copy. Per frame
  the MSCL now works ~7.5 ms instead of ~19 ms and reads 2.3 MB instead of 18 MB for the first pass. 20 s of preview took
  the CPU zones from ~41 to ~60 °C.
- Still to do: the anchor exists only for cameras with the fusion option (the rear camera); the remaining 1:1 copy into the
  app buffer.

### No request without its anchor (24/12/2026)

The rear camera of 0.4.2 and 0.4.3 reset the phone about once in four openings: a kernel panic `Unrecoverable System MMU
Fault!!` after `From [MCSC], SysMMU WRITE PAGE FAULT` on MCSC port M1P. With the anchor buffers kept until the preview copy,
a stall of the Samsung HAL (`FUSION_BUF Failed to getBuffer`, request errors) left all 13 busy; `takeAnchor` logged "no free
anchor buffer" and the request went to the HAL without the anchor stream. The HAL then takes the 12 MP YUV frame through
M1P (`MCSC_PREVIEW_CALLBACK`) of the live pipe, `[Preview Stream] PREVIEW(0) ... CB(1)`, which the fusion camera never sets
up for that size (on the slave pipe its buffers are 1872x1408), and the MCSC wrote past them. On the single cameras (front,
ultra-wide alone) the same request shape is normal and M1P is set up.

- `src/session.cpp`: `waitForAnchor` takes the anchor before any buffer of the request is registered; with none free it
  waits up to 1 s (`kAnchorWaitMs`) for one back from the HAL (the result path wakes it, `anchorFreed_`) or out of a
  preview copy (5 ms polls, the pins live under `gAnchorLock`), and otherwise the request fails instead of going to the HAL
  without it. RAW requests still carry no anchor (reprocessing, 23/12). The pool is max_buffers + 4 (15 on the rear
  camera).
- Device (S20+, bind mount, adapter `9e98c51a…`): 19 openings of the rear, front and ultra-wide cameras with lens switches,
  no reset, two exhaustions caught ("waited 13 ms" and "waited 10 ms for a free anchor buffer"), no failed request.

### MSCL client: QoS and context reuse (23/12/2026)

`src/hwscaler.cpp` never told the driver a frame rate, so the MSCL ran at whatever INT/MIF clock the system was at. The
exynos5-scaler driver takes `SC_CID_FRAMERATE` (V4L2_CID_EXYNOS_BASE + 110, execute-on-write; Samsung's libacryl writes it
before every request, `acrylic_mscl3830.cpp`) and turns it into the INT clock the larger rect needs (pixels x rate / 4.74
pixels a clock for 4:2:0, `mscl_ppc_table`), then requests the lowest `mscl_qos_table` level that reaches it (S20+: INT 200,
266, 400, 533 MHz with MIF 676 to 2028 MHz) for 50 ms; above the top level it requests nothing. The client now writes a rate
before every job, sized for a ~5 ms job (200, lowered to fit the top level; 0 first after a reconfiguration so the level is
recomputed), and a call prefers a free context already streaming with its shapes (each reconfiguration is STREAMOFF,
REQBUFS, S_FMT, STREAMON). `hyos_mscl_test 20` (ms per job, before -> after): 4032x3024 to 1440x1080 9.7 -> 4.1, NV21 to
NV12M 12 MP 13.5 -> 6.2, in-place swap 6.8 -> 6.0, top-bottom mirror 14.1 -> 6.2, 12 MP copy 14.3 -> 6.5. The preview's two
1.5 MP passes stay at ~3.3-4 ms: at the lowest level (they need ~65 MHz), which is also the efficient one, since a higher
level renewed every 33 ms would keep the memory clock at its top while the camera is open.

### The quick thumbnail's colors (23/12/2026)

The thumbnail the camera app shows right after the shutter had red and blue swapped (a dark red scene showed blue); it
became right only when the gallery opened the saved photo. It does not come from the photo pipeline: the core's
`[EarlyPic]` takes the anchor frame of its quickview queue (format 0x11, a copy of the preview the engine wrote) and
`mihal::StreamBufferWraper::copyFromImpl` fills the app's YUV stream (1440x1080 YCbCr_420_888, 0x23) with it. From the
disassembly of `libmicamera_hal_core.so`, `copyFromImpl` dispatches on the destination (`w23`) and source (`w24`) stream
formats: 0x11 into 0x23 goes to `copyFromIdenticalFormat`, which maps both ImageBuffers (`processData`:
`GraphicBufferMapper::getAllocationSize`, then lock) and copies min(size) bytes with one `memcpy`; the same function copies
every preview frame into the quickview queue (0x11 into 0x11). Both buffers are a packed 1440x1080 in one DMA-BUF here
(2334720 bytes, pitch 1440, chroma right after the luma, plus a 12288-byte metadata fd), so the bytes landed in place, but
in V-U order, while the app reads its 0x23 stream as U-V, the Xiaomi stack's convention for that format (the photo frames
already follow it, `swapChroma` in `src/gralloc.cpp`).

- `service/streambuffer_compat.cpp`: the service defines `copyFromIdenticalFormat` (exported, so the core's PLT binds to
  it). For two semi-planar 4:2:0 frames of the same size (0x11 or 0x23) with status OK it waits for the destination's
  acquire fence (the core's `waitAndCloseAcquireFence`) and has the adapter copy by layout, V-U for 0x11 and U-V for 0x23;
  anything else, and any failure, goes to rodin's function. Fields used: +64 the buffer status, +68 the acquire fence,
  +112 the `mihal::ImageBuffer`; the ImageBuffer getters are the core's exported functions.
- `src/yuv_copy.cpp` (exported `hyos_micam_yuv_copy`): each plane where its buffer's layout says, from the mapper's
  PLANE_LAYOUTS or, when the mapper has none (the core's buffers, imported by libui, get none from `yuvPlanesOf`), the packed
  layout of a DMA-BUF too small for a wider pitch; one 1:1 MSCL pass (NV21 to NV12 when the orders differ), the CPU when
  the MSCL refuses. Each distinct pair of layouts is logged once.
- Device (bind mounts, rear camera): the thumbnail now has the preview's tint (mean RGB of the thumbnail 28/15/19 against
  39/19/22 for the preview; 19/22/31 before), the photo is saved as before, no crash. The quickview copies left the CPU:
  3.5-3.8 ms each on the MSCL (about 30 a second while the preview runs).
- Still to do: `yuvPlanesOf` has no answer for buffers imported by libui; the packed rule covers the 1440x1080 streams,
  other sizes with a wider pitch still go to rodin's copy.

### Buffer leak after photos, and the mirror copy on the MSCL (23/12/2026)

The owner found the phone slow and warm after a few photos. `hyos_micam_service` held 92 DMA-BUFs,
843 MB (46 4032x3024 YUV buffers of 18.3 MB, each with its 12 KB metadata buffer, all mapped) with
no camera open; 2 GB of 7.5 GB free and 1 GB in swap. Restarting the provider freed them. Short
open/close tests counted the leftover buffers (`dmabuf_few.sh`-style counts of `/proc/<pid>/fd`):

- Preview only: 2 left. One photo: 6, two photos: 12, plus 1-3 the HAL kept at the close. With the
  core's logs on (`Mivi3LogLevel` 2, all groups), the core's `ImageBuffer` total ended at 104 MB
  after one photo and 209 MB after two: its own 4032x3024 buffers of streams 65539/65540, which it
  counted at the HAL for ever.
- Cause 1, the companion mirrors: a still request of the multi-frame photo carries one YUV stream;
  the adapter adds a buffer of the other preview stream (a companion, `companionBuffers`), here the
  mirror stream 65540 (a copy of 65539, filled in `fillMirrors`). `fillMirrors` put it into the
  frame's result like a mirror the core had asked for; the core ignored a buffer it had not asked for
  in that frame and never took it back. Companion mirrors now go back through `returnStreamBuffers`
  (unused, without the copy), as the other companions do.
- Cause 2, the close: mirrors still waiting for their primary, and buffers the HAL still held when
  it closed, were only freed in the adapter. After the HAL's flush and after its close they now go
  back to the core (`returnPendingMirrors`: failed buffers of their frames, companions through
  `returnStreamBuffers`; the buffers left at the HAL through `returnStreamBuffers`).
- Checked: one photo and then two photos in a session: 0 buffers left after the close, the core's
  `ImageBuffer` total back to 0 MB.

The same tests measured the mirror copy: in the photo mode the core asks for both 4032x3024 YUV
streams in every preview request, and the adapter filled the mirror one with a CPU copy of the
primary, 10-13 ms a frame, about 24 a second (a third of a big core and ~1 GB/s of memory traffic).
It now goes through `hyos_micam_yuv_copy` (a 1:1 MSCL pass, the bytes kept in their order, the CPU
copy as the fallback): about 9 ms a frame on the MSCL, which it shares with the anchor and quickview
copies; the preview stayed at 29-30 fps and the photo saved. The same session timed the multi-frame
merge of a 6-frame burst: 0.5-0.8 s on the CPU against 2.7-2.9 s on the GPU (the CPU became the default the same evening, owner's decision).

## Hardware JPEG (SMFC, 22/12/2026)

The photo graphs end in rodin's `swjpegencode`, whose `mialgo::JpegCompressor` encoded the 12 MP frame on one CPU core with the
vendor libjpeg-turbo 2.1.5.1 (`JDCT_IFAST`). The Exynos 990 has a JPEG encoder block, SMFC ("Still MFC", kernel driver
`exynos-jpeg`, `drivers/media/platform/exynos/smfc`, `/dev/video12`, labeled `video_device`, which `hal_camera` may already open
and ioctl). Two new pieces move the encoding there, without Samsung's `libhwjpeg` (our own client on the driver's V4L2 interface):

- **`src/hwjpeg.{h,cpp}`**, the SMFC client: I420 in one buffer (`V4L2_PIX_FMT_YUV420`, no stride: the driver puts Cb right after
  the luma and Cr a quarter later) on the OUTPUT queue, JPEG on CAPTURE (the formats choose compression), the caller's quantization
  tables through the driver's `V4L2_CID_JPEG_QTABLES2` (luma then chroma, zig-zag order like the driver's default tables, which
  replaces its quality factor), 4:2:0 chroma, user-pointer buffers (vb2 dma-sg pins them and syncs the caches), one open of the
  device per photo. The hardware writes the whole stream (SOI, DQT, DHT, SOF0, SOS, data, EOI) with the annex K Huffman tables. The
  driver programs no stream size limit for compression, so the output buffer is 4 bytes per pixel plus 1 MiB (the raw 4:2:0 image
  is 1.5; real photos are well under 1).
- **`service/jpeg_compat.cpp`**, the libjpeg entry points `jpeg_start_compress`, `jpeg_write_raw_data`, `jpeg_finish_compress`,
  `jpeg_abort_compress` and `jpeg_destroy_compress`, defined and exported by `hyos_micam_service` like the mapper entry points, so
  `swjpegencode` (and any other library of the process) binds to them; libjpeg's own definitions are reached through
  `dlopen("libjpeg.so")`. The disassembly of `swjpegencode` gives the flow: `jpeg_CreateCompress(cinfo, 62, 520)`, `jpeg_mem_dest`,
  `jpeg_set_quality(q, TRUE)`, YCbCr raw data with luma 2x2 and chroma 1x1, `jpeg_start_compress`, EXIF as APP1 and the ICC
  profile as APP2 (`jpeg_write_marker`), one `jpeg_write_raw_data` per 16 luma rows driven by `next_scanline`, then
  `jpeg_finish_compress`; `static_assert`s pin the struct layout it was built with (size 520, `comp_info` 88, `raw_data_in` 256,
  `next_scanline` 304). libjpeg's `jpeg_start_compress` still runs (SOI and JFIF APP0), the markers still go through libjpeg into
  the destination, the rows are copied into an I420 image, and at the finish the hardware stream after its SOI and any APPn
  (`src/jpeg_stream.h`, `findBody`: one baseline frame of the right size, the EOI found from the end) is written through the
  caller's destination manager, followed by `term_destination` and `jpeg_abort_compress`, as libjpeg's finish does. The
  quantization tables are libjpeg's own (`jpeg_set_quality`), so the quality is the one the request asked for.

Taken by the hardware: raw 4:2:0 YCbCr, 8-bit, one sequential Huffman scan, no restart markers, tables 0 (luma) and 1 (chroma),
even sizes of 16 to 16368 pixels, at least 1 MP (thumbnails stay on libjpeg). Anything else, a hardware failure or a stream that
does not parse hands the rows already received to libjpeg, which finishes the photo. `/data/vendor/camera/hyos_jpeg_software`
present keeps every compression on libjpeg (for an A/B test). Logs: `logcat -s HyosJpeg HyosSmfc` (one line per photo with the
hardware time, the row copy time and the stream size).

Checks: `tests/jpeg_stream_test.cpp` (host, in `scripts/micam_adapter_build.sh`): annex K tables in zig-zag order equal the
driver's default tables, libjpeg quality scaling, stream parsing (APPn and COM skipped, padding after the EOI, progressive or
truncated streams refused). The build and static audit passed (the service exports the five entry points and does not link
libjpeg). **Not tested on a device.** The device test (`tests/smfc_test.cpp`, `hyos_smfc_test`, published in `test/`, outside
vendor) encodes a synthetic image on the hardware and with libjpeg (same quality, same raw input as the plugin), decodes both and
prints time, size and PSNR per plane; it fails when the hardware fails or its luma PSNR is more than 1 dB below libjpeg's:

```
adb push out/micam-adapter/y2slte/current/test/hyos_smfc_test /data/local/tmp/
adb shell su -c '/data/local/tmp/hyos_smfc_test 4032 3024 95 3 /data/local/tmp'
```

Then the camera app with the new service (kit or image) and `logcat -s HyosJpeg HyosSmfc`. Open points for that test: the
table order the hardware expects (zig-zag assumed from the driver's tables; a wrong order shows as a low PSNR), what the
hardware leaves after the EOI, and the time of pinning the 48 MiB output buffer.

Next steps toward no CPU copy: the plugin still turns the NV21 frame into planar rows and the service copies them (about 18 MB per
photo); the SMFC reads NV21 (`V4L2_PIX_FMT_NV21`) straight from a DMA-BUF, so a later step can take the frame's DMA-BUF from
`JpegCompressor::compressImage` instead of the rows.

### Other CPU steps and the Exynos blocks (22/12/2026)

The owner asked about an "MPI" for the CPU steps: there is no block of that name on the Exynos 990 (kernel
`drivers/media/platform/exynos`, LineageOS vendor and the rodin and nezha blobs searched). The blocks the kernel exposes and
the CPU steps they could take:

| CPU step today | Block | Kernel interface |
|---|---|---|
| Photo JPEG (`swjpegencode`) | SMFC (Still MFC) | `/dev/video12`, V4L2 m2m (above) |
| Scaling, crop past 8x, copy to the NV12M recording buffer | MSCL, our client since 08/12 (`src/hwscaler.cpp`), CPU fallback | `/dev/video50`, V4L2 m2m |
| NV21 to NV12 of the photo frames (`swapChroma`) | MSCL (same-size format conversion), moved on 22/12 (below) | `/dev/video50` |
| Front camera mirror (`swflip`) | MSCL (`V4L2_CID_HFLIP`, `VFLIP`, `ROTATE`), moved on 22/12 (below) | `/dev/video50` |
| Lens distortion of the ultra-wide | GDC (`camera-pp/gdc`, firmware `gdc.bin`) | V4L2 m2m (camera-pp) |
| JPEG size tuning | JSQZ (quantization tables from the image) | `/dev/jsqz` (`jsqz_device`) |
| Copies between the photo nodes (`miCopyBuffer`) | MSCL (1:1 pass), moved on 23/12 (below) | `/dev/video50` |
| MFNR and RAW burst merge (`hwproc`) | GPU (OpenCL, as Raw2Yuv) or the NPU; no ISP path exposed for it; the YUV MFNR alignment and merge moved to the GPU on 23/12 (below) | OpenCL / EDEN |

The MFC block is the video codec (H.264, HEVC, VP9), already used by the recording through Codec2.

## Chroma swap and front mirror on the MSCL (22/12/2026)

The owner's direction: like Samsung, run the camera steps on the dedicated blocks rather than the CPU, against lag and
heat. After the JPEG, the two per-photo CPU passes the MSCL can do moved to it. Not tested on the device.

- **Chroma swap.** `swapChroma` (`src/gralloc.cpp`, called by the session's `stillChroma` for every YUV frame of a
  STILL_CAPTURE request) is now one MSCL pass from the buffer into itself: NV21 in, NV12 out, 1:1. In place is safe at
  1:1: the polyphase filters then use phase 0 of their "8:8" tables, the identity (512 on the centre tap, 0 elsewhere:
  `sc_coef_8t_org` and `sc_coef_4t_org` in `scaler-regs.c`), so every output pixel depends only on the input pixel at the
  same place, read before it is written, and the copy is exact. The CPU loop stays as the fallback. Both paths keep the
  old layout assumption (stride == width, chroma right after the luma in fd 0); on the gralloc4 vendor that still has to
  be seen on the device.
- **Front mirror.** rodin's `com.xiaomi.plugin.swflip` (disassembly): `processRequest` takes port 0 in and out and checks
  `isEnabled` (`xiaomi.flip.enabled`; with the mirror off it only calls `miCopyBuffer`); `processBuffer` reads
  `xiaomi.device.orientation` and calls `MiSwFlipPlugin::process(in, out, orientation)` through the plugin's PLT, which
  reverses the rows when the orientation is a multiple of 180 (the front sensor is mounted sideways) and the columns
  otherwise, both planes, with CPU loops over the 12 MP frame. `service/swflip_compat.cpp` replaces `process` (exported
  by `hyos_micam_service`, like the `jpeg_*` entry points): `mirrorImage` (`service/scaler.cpp`) runs it on the MSCL
  with `V4L2_CID_VFLIP` or `V4L2_CID_HFLIP` (new `hyos::mscl::mirror`, the flip set per context with `VIDIOC_S_CTRL`
  when it changes); rodin's own `process` runs when the MSCL refuses or fails (found by `dlopen` with `RTLD_NOLOAD` of
  the plugin's soname, or of the library holding the caller).
- **Buffers without fds.** swflip builds its `MiImageBuffer`s from the engine's ImageParams without the plane fds (they
  stay 0). The service finds the DMA-BUF from the mapped address (`src/dmabuf_find.h`): the `/proc/self/maps` line
  holding `plane[0]` names the file, and `/proc/self/fd` has a descriptor with the same name. Only names that belong to
  one live buffer are looked up: the Exynos ION `anon_inode:dmabuf_ion-<id>` (the ION buffer IDA,
  `drivers/staging/android/ion/ion_exynos.c`, and `dma-buf.c`); the found DMA-BUF must have the size of the mapping
  from `plane[0]`, so `plane[0]` is its start. The preview scaler goes through the same check: a buffer's own `fd[0]`
  is taken only when its name is the mapping's.
- **Limits.** The mirror takes only semi-planar 4:2:0 (0x23, 0x11), the same size in and out, two different buffers,
  and no padding in the mirrored direction (stride == width left-right, luma rows == height top-bottom) until the device
  test tells whether the MSCL mirrors inside the rect or across the buffer. With the mirror off, swflip's
  `miCopyBuffer` stays a CPU copy, like the other node-to-node copies (moved to the MSCL on 23/12, below).
- **Switch.** `/data/vendor/camera/hyos_mscl_software` puts both steps back on the CPU (checked at most once a
  second, logged when it changes); the preview scaling is not affected.
- **Checks.** Host test `tests/dmabuf_find_test.cpp` in the build (24 checks: the mapping, its offset and name, a new
  close-on-exec descriptor of the same file, nothing once the file is closed, the stack, the DMA-BUF and unique names);
  the build checks that the service exports `MiSwFlipPlugin::process` and that rodin's swflip still calls it through a
  JUMP_SLOT; full adapter build passed (`out/logs/micam_adapter_build/20261222T231409Z.escA9Q.log`).
- **Device test.** `adb push out/micam-adapter/y2slte/current/test/hyos_mscl_test /data/local/tmp/` and
  `adb shell su -c '/data/local/tmp/hyos_mscl_test 20'`: cases 4 to 6 must print "identical to the CPU swap" and
  "identical to the CPU mirror" (both directions), "mirror in place: refused" and PASS, with the hardware and CPU times;
  the two `info:` lines tell whether the MSCL mirrors inside the rect. In the app: `logcat -s HyosMscl HyosSwFlip
  HyosMicamScaler HyosMicamAdapter`, with "chroma swapped to NV12 on the MSCL in N us" for every photo and "mirror on
  the MSCL" for a front photo.

## Node copies on the MSCL and MFNR on the GPU (23/12/2026)

The next two CPU steps of a photo, done in the owner's free night window. Neither is tested on the device: the camera of
0.4.0 does not open until the AIDL allocator comes back (0.4.1).

### Copies between the photo nodes

- **What they were.** rodin's `mialgo2::PluginUtils::miCopyBuffer(dst, src)` (`libcom.xiaomi.pluginutils.so`,
  disassembly) copies min(height) rows of min(stride) bytes per plane with `memcpy` (YUV 4:2:0 formats 0x11, 0x22, 0x23,
  0x36; RAW16 and RAW10 as one plane; a few MediaTek formats) and returns 0, or -1 for an unknown format. A capture plugin
  with nothing to do calls it through its PLT: filter without a filter, watermark off, swflip with the mirror off, movie
  effect off, and `rawsuperlight_turbofusion`; pluginutils calls it through its own PLT too. Every photo crossed the graph
  as several 12 MP copies.
- **Now.** `service/copy_compat.cpp` defines the symbol in `hyos_micam_service`, which interposes the plugins' PLT calls
  like `MiSwFlipPlugin::process`. A same-size copy between two semi-planar 4:2:0 DMA-BUFs (0x23 or 0x11; found from the
  mapped addresses when the plugin hands no fds, `src/dmabuf_find.h`) is one MSCL pass (`copyImage`,
  `service/scaler.cpp`), exact at 1:1 for the same reason as the in-place chroma swap. Anything else, and any failure,
  calls rodin's own function (`dlopen` of pluginutils with `RTLD_NOLOAD`, then `dlsym`). rodin's memcpy plugin is not
  affected: `scripts/micam_stack.sh` already renamed its import to `hyos_micam_resize`.
- **Switch.** `/data/vendor/camera/hyos_mscl_software` keeps the copies on the CPU too. Log tag `HyosMiCopy` (counts and
  the mean MSCL time).
- **Checks.** The build checks the service export and the JUMP_SLOT of rodin's filter plugin; `hyos_mscl_test` gained a
  1:1 copy case (6b), compared byte for byte, with the MSCL and `memcpy` times. Commit `747a86a`.

### MFNR on the GPU

- **What moved.** The two heavy steps of `plugins/hwproc/mfnr.cpp`, on the Mali through OpenCL (`mfnr_cl.cpp`, like
  `raw2yuv_cl.cpp`: `libOpenCL.so` opened with `dlopen`, no link-time dependency):
  - the full-resolution refinement of every 64×64 tile (±3 px around the 1/4-scale prediction), kernel `alignTiles`, one
    work-item per tile;
  - the merge of the 2×2 blocks (weights, luma and chroma sums, rounding), kernel `mergeBlocks`, one work-item per tile
    column and block row, with one `atomic_add` per frame for the weight statistics.
  BSS, the global alignment, the 1/4-scale tile predictions and the noise bins stay on the CPU (small images); the
  predictions now run one thread per frame.
- **Same result as the CPU.** The kernels use the CPU code's integer arithmetic, so the photo is the same bit for bit.
  For that the search cost became an integer on the CPU as well: `100 × SAD + samples × distance` instead of
  `mean + 0.01 × distance` (the same order, since every candidate of a tile compares the same number of samples). The
  CPU host test still gives +5.8 and +5.7 dB with the same offsets and weights.
- **Source.** `mfnr_kernels.cl` is plain OpenCL C in the common subset of C and C++ (scalar types, no vectors or local
  memory). CMake embeds it as a string (`generated/mfnr_kernels_cl.h`, `file(READ)` and `file(CONFIGURE)`), and the host
  test compiles the same file as C++ with the OpenCL qualifiers and `get_global_id` defined as plain C++.
- **Fallback.** `merge()` takes an optional `Accelerator`. A step the GPU refuses or fails (no OpenCL, build error,
  allocation, enqueue) runs on the CPU (the alignment frame by frame). The plugin creates the OpenCL accelerator once
  per process. Since 23/12/2026 (evening, owner's decision) the CPU is the default: on the device a 6-frame burst took
  0.5-0.8 s on the CPU against 2.7-2.9 s on the GPU (see "Buffer leak after photos"); `/data/vendor/camera/hyos_mfnr_gpu`
  (checked for every photo) puts both steps on the GPU. (Before, the GPU was the default and `hyos_mfnr_cpu` the
  switch.) The `HyosHwproc` line of each photo says "alignment on the GPU/CPU, merge on the GPU/CPU".
- **Checks.** In the build:
  - `mfnr-cl-syntax`: the kernels with the host clang (`-x cl -cl-std=CL1.2`), which also caught `half` used as a name;
  - `mfnr-cl-test` (`tests/mfnr_cl_test.cpp`): the merge with the kernels run as C++ against the CPU merge at
    1024×768×5, 1000×760×8 and 512×384×3 (padded pitches, `tests/mfnr_burst.h`). In all three: 0 bytes differ, the same
    reference, offsets and frame weights, both steps on the accelerator, and a refusing accelerator gives the CPU result.
  Full adapter build passed (`out/logs/micam_adapter_build/20261223T031502Z.aeB0ln.log`).
- **Device test.** `adb push out/micam-adapter/y2slte/current/test/hyos_mfnr /data/local/tmp/` and
  `adb shell su -c '/data/local/tmp/hyos_mfnr 4032 3024 6 3'` (width, height, frames, runs): a synthetic burst merged on
  the CPU and on the GPU, with both times; PASS when 0 bytes differ, both steps ran on the GPU and the reference is the
  same. Then a photo in the app with `logcat -s HyosHwproc`.

## The Samsung HAL's multi-frame still (research, 23/12/2026)

The owner asked whether the MFNR could run in the ISP, as on the Samsung camera. The Samsung HAL has that path: the
"capture TNR" or MF still. A capture takes up to 7 bayer frames, aligns them with the `BayerGDCLib` plugin
(`PIPE_BAYER_GDC_*_REPROCESSING`) and merges them progressively in the ISP's TNR reprocessing nodes
(`TNR_SRC/DST_IMG_REPROCESSING` and a weight map). Result: it does **not** work for our client yet, and the CPU MFNR
stays (0.5-0.8 s for 6 frames). What we found, with offsets in `libexynoscamera3.so` (sha256 `a1eca6e0…f99e`, the same on the
device and in the port):

- **Gate 1, configure time.** `ExynosCameraParameters::m_checkCaptureTNR` (0x287d84) gives captureTNR 0 to third-party
  clients.
  - `set_parameters "samsungcamera=true"` before `configure_streams` (switch `/data/vendor/camera/hyos_params_first`)
    gives `isCaptureTNR(1)`, but then the YUV stream never takes the capture path.
  - `samsungsdk=true` keeps TNR off (shooting mode check under mode 6) and crashed the HAL's flush.
  - A test copy of the library with two branches patched passes third-party clients through the shooting mode mask and
    ignores the mode-6 restriction: at 0x287de4 `tbz` becomes `nop`, at 0x287e10 `tbz` becomes `b 0x287e40`. It gives
    `isCaptureTNR(1)` and `CONFIG_MODE::NORMAL_TNR` with our normal parameters. This copy is an analysis artifact in
    `out/analysis/mfstill/` and is not committed.
- **Gate 2, the capture path of a YUV stream.** `ExynosCameraRequestManager::registerToServiceList` (log at 0x1afad8)
  moves a request's CALLBACK buffer to CALLBACK_STALL, the reprocessing path, in one of two cases: the request has a
  reprocessing input, or `ExynosCameraRequest::needHQYuvCallback()` (0x177a9c) returns true. That needs three things:
  - the stream carries `HQ_YUV_CB`, which `ExynosCamera::m_enumExtraStreamInfo` gives every YCbCr_420_888 stream of a
    non-Samsung client without a physical camera id;
  - the capture intent is STILL_CAPTURE;
  - the noise reduction or the edge mode is HIGH_QUALITY.

  The probe's still requests with STILL_CAPTURE alone stayed `PREVIEW_CB`. With NR and edge at HIGH_QUALITY, which the
  MIVI core already sends, they moved to CALLBACK_STALL.
- **Gate 3, the MF still request.** `checkAndSetupTnrMfStillCapture` (0x287eb0) is called from `m_captureFrameHandler`
  (0x20c7e0), skipped only for shooting mode 20 (`getMode(4)`). `getDynamicShotInfo` (0x286c24) builds its input from the
  last request values:
  - `samsung.android.control.dynamicShotHint` (0x8000003b, int32): the mode is `hint >> 16`, and with mode 0 the
    subtype is `hint & 0xffff`;
  - `samsung.android.control.dynamicShotDeviceInfo` (0x8000003d, int64): the low byte is the frame count (1-7), bits
    8-15 go to field 12.

  With hint 205 and count 6 the HAL logs `isTnrCapture(1) ShotMode[0, 205, 6]` and `MFStillMaxFrameIdx = 5`, and adds 5
  internal frames (FRAME_TYPE 7) to the request's frame.
- **The protocol does not fit.**
  - The internal frames take the bayer of the next frames marked for capture. `m_previewFrameHandler` marks a preview
    frame only for a request with a capture stream (per stream class; the starting value is `getMode(27)`, the GMV mode,
    whose getter always returns 0).
  - So the other frames have to come from more still requests. But every still request handled while the MF flag is on
    opens its own MF capture, and the captures pile up.
  - The flag (Params+56432) is set by `checkAndSetupTnrMfStillCapture` and cleared only in `m_captureStreamThreadFunc`
    when the merged photo goes out.
  - The HAL also keeps the last value of its vendor controls: a later request without the tag repeats it, and hint 0
    with count 0 leaves the flag on.
  - The Samsung camera app configures as `samsungcamera` with another stream set, and its request pattern is unknown.
- **Camera 20 (dual).** In a burst of 6 stills (only the first hinted) the internal frames got the bayer of the
  following stills' frames for `PIPE_BAYER_GDC_SRC_IMAGE_REPROCESSING` (239), but no reprocessing pipe ran a frame. The
  main frame, the last one of the merge, was dropped ("There are too many frames"), and the stills' YUV came back
  through the preview path, unmerged. Every frame logs `Handling bayer buffer failed ... CAM4 ... PIPE_3AC ret -38` (CAM4
  is the ultra wide sensor, which the probe's camera 2 opens alone). This is the same dual-mode blocker as the RAW
  capture abort on camera 20 (`reprocessing fail!!! pipeId 209`) and the reprocessing stall of 05/12.
- **Ultra wide alone (probe camera 2).**
  - The HAL used `PURE_DYNAMIC_REPROCESSING`. The internal frames took bayer for 203, and the TNR buffers grew
    (`TNR_RE_BAYER_BUF` three times, `TNR_WEIGHT_RE_BUF` once), so the merge started.
  - Then the frame selector ran out of marked frames (`bayerFrame is NULL`, -38) and the stills ended with ERROR_RESULT.
- **Patch 2, dropped.** Marking every preview frame while the flag is on: at 0x206cf0, `getMode(27)` became
  `getTnrMfStillCapture()` (0x287d78), with Params at `[sp,#864]`. The HAL crashed in
  `ExynosCameraFrameFactoryBase::pushFrameToPipe` (SIGSEGV, null pipe), because the preview frame lacks the 3AC bayer
  output that a capture request sets up.
- **What it would take.**
  - Either the Samsung app's request pattern, or a HAL patch that also sets up the 3AC bayer of the preview frames while
    an MF still runs.
  - For camera 20, the dual-mode reprocessing first (the -38 on the slave bayer). That would also unlock the RAW night
    and the SR on the main camera.
- **Test switches kept in the adapter.** They do nothing without their files:
  - `/data/vendor/camera/hyos_params_first`: its first line, or the `params` statement when the file is empty, goes
    through `set_parameters` before `configure_streams`;
  - `hyos_still_reprocess`: keeps STILL_CAPTURE instead of PREVIEW;
  - `hyos_mfstill`: `<hint> <count> [all]`. It sets the two tags on the first still of a burst (every still with `all`)
    and writes 0 on the others.

  The provider resolves both tags by name for every camera. In the probe, `--stillcount K` sends K still requests and
  dumps each one's YUV as `<dump>.still<i>`; the still requests carry NR and edge HIGH_QUALITY.
- **Probe exit.** After the capture path ran, the probe aborts in `exit()`: a static destructor
  (`ExynosCameraFusionZoomCaptureWrapper`) frees memory twice. This happens after PASS and only at process exit, which the
  provider never reaches.

## Nezha's camera kernel modules and the Exynos 990 blocks (research, 23/12/2026)

The owner asked whether nezha's kernel shows how its post-processing works. The kernel only drives the hardware. The
algorithms run in user space (CamX/CHI and Xiaomi's MIVI plugins) and in firmware, but the modules show which blocks
Xiaomi offloads to. In nezha's `vendor_dlkm` (OS4.0.7.0.XPACNXM, 404 modules):

- `camera.ko` (7.5 MB, Qualcomm Spectra): IFE, SFE, VFE and CSID (the front end), IPE, BPS and OFE behind the ICP
  firmware (offline processing; the multi-frame noise reduction and super resolution run in the IPE), JPEG
  encoder and DMA, plus sensor, OIS, flash, actuator and EEPROM.
- `msm-eva.ko` (1.3 MB, the former CVP): a separate engine with its own Tensilica firmware. Its HFI commands are
  `EVA_DME` (dense motion estimation), `EVA_WARP`, `CVP_WARP_NCC` and `EVA_DFS` (depth from stereo): the alignment and
  warp of a multi-frame merge, off the CPU and the GPU.
- Xiaomi's own: `mi_cam.ko` ("mi cam sched driver", on top of WALT: scheduling of the camera threads),
  `cameramsger.ko` (camera messager device) and `cameralog.ko`. No algorithm in them.
- GPU through `msm_kgsl.ko`; the NPU (HTP) through FastRPC (`msm-eva` depends on `frpc-adsprpc`).

The Exynos 990 has matching blocks, listed by the device's V4L2 nodes (`/sys/class/video4linux/*/name`):

- three 3AA instances (`exynos-is-30*`, `31*`, `32*`) and one ISP (`i0s`, `i0v`, `i0w`, `i0t`, `i0g`), with the TNR the
  Samsung HAL's multi-frame still uses (section above);
- **ME** (`exynos-is-me0c`, `me1c`): motion vectors from the 3AA, the counterpart of EVA's DME;
- **ORB** (`exynos-is-orb0c`, `orb1c`): feature points, which the HAL's `BayerGDCLib` alignment takes;
- **GDC** (`camerapp-gdc:m2m`, video155): a standalone memory-to-memory warp, the counterpart of EVA's WARP. Its driver
  is in the kernel tree (`drivers/media/platform/exynos/camera-pp/gdc`);
- two MCSC (`m0s`, `m1s`, outputs `m0p`-`m5p`), CLAHE (`cl0s`, `cl0c`), the MSCL (`exynos5-scaler:m2m`, video50, already
  used) and the SMFC JPEG (`exynos-jpeg`, video12, already used).

For our MFNR, the global alignment warp could move to the GDC through its own V4L2 client (as for the MSCL), and the
ME or ORB outputs could replace the CPU's motion search. That needs the 3AA nodes, which belong to the Samsung HAL's
session: the GDC is the one free to use from our side. Not started.

### Our GDC client (23/12/2026, late)

`src/hwgdc.{h,cpp}` drives the GDC (`camerapp-gdc:m2m`, found by name, `/dev/video155` on the S20+) the way
`src/hwscaler.cpp` drives the MSCL:
- one m2m context, formats and DMA-BUF queues kept while the shapes stay the same;
- the warp given before every job as `struct gdc_crop_param`, with `VIDIOC_S_EXT_CTRLS` (`V4L2_CID_CAMERAPP_BASE + 5`) and
  `use_calculated_grid` set;
- one-buffer NV12 or NV21, the chroma right after width × height.

`tests/gdc_test.cpp` (`hyos_gdc_test [w h [iterations]]`, test kit only) measured it on the device:
- **Zero grid:** gives the input back byte for byte (luma and chroma, 1024×768 and 4032×3024).
- **Units:** the grid is a virtual 8192 × 6144 over the input crop, 512 units per virtual step, whatever the crop's
  aspect. A displacement is `dx × width / 2^22` pixels across and `dy × height / (3 × 2^20)` down (`unitsX`/`unitsY`). A
  positive value makes the output read the input further right or down:
  - at 1024×768, dx 4096 moved the picture by 1.000 px and 65536 by 16.000;
  - at 4032×3024, 256 moved it by 0.250 px and 4096 by 3.935, against 0.246 and 3.9375 predicted.
- **Geometry:** grid point (i, j) sits at (j/32, i/32) of the crop. A ramp of 64 units per column gave the linear
  prediction within ±0.02 px at every sixteenth of the width; the hardware interpolates between the points (luma bicubic,
  chroma bilinear).
- **Time of a 4032×3024 job:** 73-76 ms with the camera closed, 15.7 ms with the camera app open. The GDC shares the
  MCSC clock domain the HAL holds up while streaming; the driver only takes its own INTCAM QoS when the device tree has
  `camerapp_gdc,intcam_qos_minlock`, which ours lacks.
- **Measurement note:** the shift estimate (integer SAD search plus one Lucas-Kanade step) needs a smooth texture. With
  2×2 random blocks it failed near half a pixel, which first looked like a broken right half of the grid.


### The MFNR's sub-pixel warp on the GDC (24/12/2026)

The GDC only resamples: the motion search and the merge stay on the CPU. What it adds is alignment to a fraction of a
pixel. The merge used to read each tile at a whole-pixel offset, so up to half a pixel of misalignment blurred it.

- **Step 3b of `plugins/hwproc/mfnr.cpp` (`warpFrames`, with a `Warper`):**
  - each tile offset gets a fraction from the parabola through the SSD at its four neighbours;
  - every frame gets a smooth 33×33 field, the median of the 3×3 tiles around each grid point, which leaves out a
    tile of moving content;
  - the warper resamples the frames by it;
  - each tile keeps only the integer residual of its offset against the field at its centre (local motion finer than
    the grid's ~126 px), and steps 4 and 5 read the warped frames.

  When the warper refuses, the merge goes on aligned to the whole pixel, as before.
- **Plugin (`GdcWarper` in `plugins/hwproc/plugin.cpp`), on by default since 24/12/2026 (the owner found the photos sharper and quicker; `/data/vendor/camera/hyos_mfnr_gdc_off` turns it off, checked for every photo):**
  - each warped frame goes into a cached ION buffer of the camera service (`hyos_ion_alloc`, exported by
    `service/dmabufheap_compat.cpp`). The buffers are allocated on a thread when the merge starts, so they are ready by
    step 3b;
  - the frames themselves are never written: the engine may hand the same buffer to other nodes;
  - it needs every frame's DMA-BUF (`ImageParams` plane fd) and the packed layout. Copies of a burst delivered one
    frame per call have no fd and stay on the whole-pixel path;
  - caches: the source is cleaned before the GDC reads it, the destination invalidated before the CPU reads it;
  - the node `video_device` is the MSCL's label, so no new SELinux rule.
- **Host test (`tests/mfnr_test.cpp`, with a bilinear CPU stand-in of the GDC):**
  - frames cut at fractional offsets: the reference 32.53 dB, the whole-pixel merge 38.65 dB, the warped merge 40.81 dB;
  - the moving-object scenes still show no ghost and gain about 0.4 dB;
  - `HYOS_MFNR_WARP=1 mfnr_test <dumps>` merges device dumps through the stand-in.
- **Device (bind mounts, 6 × 4032×3024 photo burst):**
  - the merge took 628-702 ms against ~520 ms without the warp, and the warp step 204 ms: 34 ms of cache syncs, 115
    ms on the GDC (about 23 ms a frame: each photo maps new buffers into the IOMMU), about 55 ms of CPU for the
    sub-pixel fit, and no wait for the buffers after the threaded allocation (265 ms before);
  - no DMA-BUF left after closing the camera;
  - on a dump of a static scene (mean tile fraction 0.2 px), the device's GDC result differs from the CPU stand-in's by
    0.058 levels on average and from the whole-pixel merge by 0.121. It keeps a little more detail than the bilinear
    stand-in (Laplacian rms 1.409 against 1.391; the GDC's luma is bicubic).
- **Pending:**
  - a handheld comparison on a detailed scene, with dumps of the same burst merged both ways;
  - lowering the CPU work: a coarse warp first would let the full-resolution search shrink from ±3 to ±1 px.

## Own plugins in place of the hardware-bound ones (plan, 27/12/2026)

Owner's decision: the MIVI plugins tied to hardware the Exynos phones lack (MediaTek APU/MDLA and ISP, Qualcomm QNN) or
to the large ArcSoft libraries are replaced by our own plugins over the CPU, the Mali GPU and the Exynos blocks, under
the same plugin names and interfaces, as `com.xiaomi.plugin.hwproc`, `libmialgoengine_custom.so` and
`hyos_misys_service` already are.

- **No app patch expected.** The app talks to the MIVI core (requests and vendor tags), never to a plugin. The core
  loads each plugin by name (`com.xiaomi.plugin.<name>.so`) from the graph JSONs, and what the app offers comes from
  the capabilities in `hyos_micam.conf`. An app patch is needed only if a feature checks the device model; so far
  keeping `"Soc": "MTK"` in `mivisettings.json` was enough.
- **Shared.** The plugins are SoC-neutral apart from the Exynos block clients (MSCL, SMFC, GDC). They serve the Exynos
  990 and the 9611 (f41). On f41 they replace the ArcSoft set (481 MB in rodin's ODM, with 1.29 GB free in super;
  `devices/f41/AGENTS.md`).

| Feature | rodin plugins | Ours | Model |
| --- | --- | --- | --- |
| Ultra wide distortion correction | `ldc` (`libmtkcam_*`) | warp on the GDC (client already in `hwproc`) from the lens calibration | none |
| Beauty, skin | `skinbeautifier`, `facebeautypreview` | edge-preserving smoothing on the GPU, guided by the HAL face rectangles | none; face reshaping (`beautydeformation`) needs landmarks (MediaPipe Face Landmarker) |
| Portrait, people | `capdepth`, `capbokeh`, `midualbokehstream` (APU/MDLA) | person segmentation, blur on the GPU | MediaPipe Selfie Segmentation (Apache-2.0, ~1 MB) |
| Portrait, any subject | same | monocular depth | Depth Anything V2 Small (Apache-2.0; Base and Large are CC-BY-NC, not usable); GPU, later the S20+ NPU |
| Super resolution | `arcsoftsr` (RAW) | multi-frame super resolution from the MFNR burst (its sub-pixel alignment on the GDC exists) | none |
| Deblur, enhance | `miaideblur`, `miaiie` (APU) | classic sharpening and denoise | none |

Model runtime: LiteRT (TFLite) with the GPU delegate over the vendor OpenCL (Apache-2.0), which runs on the Mali-G77
and the Mali-G72. Model licenses must allow redistribution; record author, source and license for each (AGENTS rule 12).

Order: (1) LDC on the S20+ ultra wide, started after the f41 rodin bring-up; (2) beauty skin smoothing; (3) portrait
by person segmentation; (4) depth and super resolution.

Open points for the LDC:

- where the ultra wide distortion comes from: `android.lens.distortion` (or the older `radialDistortion`) in the
  Samsung HAL characteristics of camera 2 and camera 20, the Samsung calibration files in `vendor/firmware`, or a
  calibration measured by us;
- which rodin graphs hold the `ldc` node (preview, photo, video of the ultra wide), what it reads (the app's
  distortion correction switch and its vendor tag) and whether the preview needs it per frame (GDC time: 15.7 ms for
  4032x3024 with the camera open, so a preview frame is cheap).
