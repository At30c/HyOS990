# MIVI RAW plugins: interface map (Exynos 990)

What the Xiaomi MIVI RAW plugins from rodin (HyperOS 4, MediaTek) read from the camera metadata,
and what our adapter has to publish so the Samsung RAW can feed them. Offline reverse engineering
on 08/12/2026 (disassembly with the NDK `llvm-objdump`, the call sites of `MiMetadata::find`, and
the log strings each getter prints). Nothing here runs on the device yet.

Plugins (`odm/lib64/camera/plugins/capture/`, rodin OS4.0.4.0.XOJCNXM):

| Plugin | Algorithm | Base class |
| --- | --- | --- |
| `com.xiaomi.plugin.arcrawhdr.so` | ArcSoft RAW HDR (rear and portrait) | `RawAlgoInputBase::ArcsoftRawBase` |
| `com.xiaomi.plugin.rawhdranchor.so` | ArcSoft RAW HDR anchor frame | `ArcsoftRawBase` (same getters) |
| `com.xiaomi.plugin.rawsuperlight_turbofusion.so` | ArcSoft super night (rear; `_front` alike) | `RawSuperlightPlugin` |
| `com.xiaomi.plugin.arcsoftsr.so` | ArcSoft RAW super resolution | `mialgo2::SuperResolutionBase` |

The analysis tools are scratch Perl scripts (call sites of `find(unsigned)` with the constant in
`w1`, of `find(const char*)` / `getTagFromName` with the string in `x1`, and the instructions
after each call). Their output is kept in `out/analysis/raw-plugins/` (`<plugin>.dis`,
`<plugin>.strings`, `<plugin>.tags`).

## How the plugins read metadata

- `MiMetadata::find` returns the 32-byte `MiEntry` (tag@0, type@8, count@16, data@24; see
  `docs/micam-adapter.md`). The getters test `count != 0` and read `data` directly. None checks the
  entry type, so the declared type must match the width they load.
- `libmtkcam_metadata.so` is only a `NEEDED` entry; no symbol from it is used. Every MTK value is
  read through `MiMetadata`, so our `camera_metadata` based implementation serves them, as long
  as the vendor tag table (`src/tags.cpp`) declares the ids with the right type.
- When a value is missing, most getters log `failed ..., from default` and carry on with a
  built-in default. The black level is the dangerous one: ArcSoft RAW HDR forces 256
  (`failed get MTK_SENSOR_DYNAMIC_BLACK_LEVEL, force set 256`), which would wreck our RAW, whose
  black is already subtracted (0).

## Android tags

| Id | Tag | Read as | Used by |
| --- | --- | --- | --- |
| `0x00000001` | `COLOR_CORRECTION_TRANSFORM` | rational 3x3 | CCM (all) |
| `0x00000002` | `COLOR_CORRECTION_GAINS` | float[4] | white balance gains (all) |
| `0x00010001` | `CONTROL_AE_EXPOSURE_COMPENSATION` | int32 | EV of each frame |
| `0x00010029` | `CONTROL_ENABLE_ZSL` | byte | SR |
| `0x0001002f` | `CONTROL_ZOOM_RATIO` | float | zoom (all) |
| `0x00070003` | `JPEG_ORIENTATION` | int32 | orientation |
| `0x00090006` | `LENS_INFO_SHADING_MAP_SIZE` | int32[2] | lens shading grid |
| `0x000e0000` | `SENSOR_EXPOSURE_TIME` | int64 | shutter |
| `0x000e0002` | `SENSOR_SENSITIVITY` | int32 | ISO |
| `0x000e0010` | `SENSOR_TIMESTAMP` | int64 | frame time |
| `0x000e001c` | `SENSOR_DYNAMIC_BLACK_LEVEL` | float[4], truncated to int | black level (all) |
| `0x000f0000` | `SENSOR_INFO_ACTIVE_ARRAY_SIZE` | int32[4] | crop math |
| `0x00110006` | `STATISTICS_FACE_RECTANGLES` | int32[4n] | faces |
| `0x0011000b` | `STATISTICS_LENS_SHADING_MAP` | float[4·w·h] | lens shading |

The log strings call the black level `MTK_SENSOR_DYNAMIC_BLACK_LEVEL`, but the id is the Android
one.

## MTK vendor tags

The ids are fixed MTK numbers (sections from `0x8000`). They are named from the plugins' own log
strings; the types come from the loads after each `find`.

| Id | MTK name | Type | Meaning, scale |
| --- | --- | --- | --- |
| `0x8006000e` | `MTK_3A_FEATURE_AWB_COLOR_TEMPERATURE` | int32 | CCT in kelvin |
| `0x80060010` | `MTK_3A_FEATURE_AE_SENSOR_GAIN_VALUE` | int32 | analog gain, 1024 = 1x |
| `0x80060011` | `MTK_3A_FEATURE_AE_ISP_GAIN_VALUE` | int32 | digital gain, 4096 = 1x |
| `0x80060012` | `MTK_3A_FEATURE_AE_LUX_INDEX_VALUE` | int32 | MTK lux index |
| `0x80040006` | `MTK_MFNR_FEATURE_BSS_GOLDEN_INDEX` | int32 | reference frame of a burst |
| `0x800b0020` | `MTK_CONTROL_CAPTURE_RAW_BPP` | int32 | RAW bits (10) |
| `0x800b0022` | crop region (name not printed) | int32[4] | super night crop; all zero = none |
| `0x801e0002` | `MTK_HALCORE_SENSOR_SCENARIO` | int32 pairs | {sensor id, scenario} |
| `0x80240001` | user zoom (name not printed) | — | super night zoom rect, `m_userZoomRatio` |
| `0x91000121` | Xiaomi MTK-side flag | byte | super night `initialize` |
| `0x910100ae` | Xiaomi MTK-side flag | byte | super night `preProcessInput` |
| `0x910000b9` | Xiaomi MTK-side blob | byte[≥256] | super night copies 1024 bytes into its RAW info |
| `0x910100ec` | `XIAOMI_ANCHOR_PRIVATE_INFO` | blob | RAW HDR anchor data, copied whole |

Our vendor tag table must not let these collide with the Samsung HAL's own vendor ids (the
Samsung sections also start at `0x8000`, for example `samsung.android.control.recordingMaxFps`
is `0x80000040`). The plugin side only ever sees our merged table, so the collision check
belongs in `src/tags.cpp` when the MTK ids are added.

## Xiaomi named tags

Declared in `hyos_micam.conf` already: `xiaomi.multiframe.inputNum` (int32),
`xiaomi.hdr.raw.enabled`, `xiaomi.supernight.raw.enabled`, `xiaomi.superResolution.enabled`,
`xiaomi.hdr.sr.enabled` (byte), `xiaomi.superResolution.cropRegionMtk`,
`xiaomi.statistics.faceRectangles` (int32).

Missing from our conf (MTK's vendor tag provider declared them on rodin):

| Name | Type | Meaning, scale |
| --- | --- | --- |
| `xiaomi.sensorinfo.colorFilterArrangement` | byte | Android CFA enum (GRBG = 1 on the S20+ wide) |
| `xiaomi.supernight.brightlevel` | int32 | white level (1023 for our 10-bit RAW) |
| `xiaomi.supernight.blacklevel` | — | super night looks it up but overwrites the entry with the next `find`: unused |
| `xiaomi.supernight.expindex` | int32 | MTK exposure index |
| `xiaomi.supernight.gammainfo` | int32[n] | dynamic gamma table (SR) |
| `xiaomi.sensorSize.size` | int32[2] | sensor width, height |
| `xiaomi.ae.mid.tonegain` | int32 | Q10 (1024 = 1.0) |
| `xiaomi.ae.dark.tonegain` | int32 | ×1/1024 |
| `xiaomi.ae.brightness.value` | int32 | brightness value |
| `xiaomi.user.offset.ev` | int32 | user EV offset |
| `xiaomi.re.calculate.lsc` | byte | ask the plugin to recompute the lens shading |
| `xiaomi.hdr.anchor.enabled` | byte | turns the anchor plugin on |

The plugins also read the AE/scene tags `xiaomi.ae.average.frame.luma`,
`xiaomi.ae.average.face.luma`, `xiaomi.ai.asd.Haze`, `xiaomi.ai.asd.FaceAverageBrightness`,
`xiaomi.hdr.ae.dynamic.b2m`, `xiaomi.hdr.custom.*`, `xiaomi.safe.exposure.enabled`,
`xiaomi.bokeh.*`, `xiaomi.flash.mode`, `xiaomi.snapshot.imageName` and the session's
`stylizationType`/`BokehMode`; those have usable defaults.

## RAW input formats

The ArcSoft code takes `ASVL_PAF_RAW10_<CFA>_16B` and `RAW12_16B` (one sample per 16-bit word).
The Samsung RAW16 we measured (`out/logs/raw-20261208/`: 10-bit values, GRBG, black already
subtracted, white 1023) is `ASVL_PAF_RAW10_GRBG_16B`, so no repacking is needed.

## What the Samsung side lacks

- Lens shading: the HAL publishes a 1x1 shading map, but the RAW is not shading-corrected (green
  corner/centre 0.37). Our own LSC table has to be measured (flat field) and published as
  `LENS_SHADING_MAP` with its size.
- Black level: publish `SENSOR_DYNAMIC_BLACK_LEVEL` = 0 (or the measured residual) so the HDR
  plugins do not fall back to 256.
- Gains and CCT: the Samsung result has the sensitivity and the exposure, not the analog/digital
  split; the split and the CCT come from the Samsung vendor result tags or are derived.
- Noise profile: the HAL's static noise profile is a placeholder (0.0019, 0); a measured one is
  needed for the denoising strength.
- Raw2Yuv: the RAW plugins output RAW; the step that develops it to YUV is ours, on the Mali GPU
  first and the Exynos ISP later (owner decision, 08/12/2026).

## Adapter side (08/12/2026, built, not tested on the device)

The vendor tag table and the frame results now carry what the plugins read, all from
`hyos_micam.conf` (syntax in `src/config.h`):

- `tag <name> <type> <id>` keeps a fixed id. `src/provider.cpp` puts these tags in their own
  sections by name. When a Samsung tag already has the id with the same type, the Samsung tag
  serves it, and the name is kept as an alias so `result`/`derive` can still name it. That is
  the case for `com.mediatek.mfnrfeature.goldenindex` = Samsung
  `availableFullPreviewStreamConfigurations`: both are int32, one static, one per frame. A
  different type is an error.
- `reserve <id>` keeps a section free. Before this change the numbered Xiaomi sections ran from
  `0x800e` to `0x80d3` (200 Samsung tags in sections `0x8000`–`0x800d`). That range landed
  Xiaomi tags on MTK's `0x801e0002` and `0x80240001`. The numbering now skips every section of a
  fixed or reserved id. Xiaomi tag ids are only used at run time (everything resolves them by
  name), so renumbering is safe.
- `result <id|*> <tag> <values | @characteristic>` and `derive <id|*> <tag> <source> <factor>`
  go into the frame result, the one that carries `android.sensor.exposureTime`. `result` values
  replace the HAL's. `derive` scales an entry of the same result, Samsung tags included.

Shipped values:

- black level 0;
- white level, CFA and pixel array from the characteristics;
- RAW bpp 10;
- ISP gain 1x (4096);
- sensor gain = ISO × 10.24 (ISO 100 = 1x, the whole gain treated as analog);
- CCT from `samsung.android.control.colorTemperature`.

The Samsung split and scale are to confirm on the device. The 11 Xiaomi tags are declared
(`xiaomi.supernight.blacklevel` is read and then discarded by super night, so it is left out).

To check on the device:
- cameraserver must accept a section whose ids share a section number with a Samsung one
  (`com.mediatek.3afeature` inside `0x8006`);
- the result values must show up in the frame results;
- the Samsung `colorTemperature` and `gain` values must have the assumed scale.

## Calibration of the wide camera (08/12/2026, on the device)

Tools:
- `hyos_micam_probe` gained `--rawcount N` (N consecutive RAW frames, `<dump>.raw16`,
  `<dump>-1.raw16`...) and `--iso N --exposure MS` (AE off). It also prints the Samsung 3A values
  and the adapter's added values of each result.
- `tests/raw_calibrate.c` is a host tool (`cc -O2 -o raw_calibrate raw_calibrate.c -lm`) with
  three modes: `dark`, `flat` and `flatfit`.
- Captures ran on the wide camera alone (Samsung 0), with the HyperOS camera app closed. The app
  reopens the camera after each provider restart, and the probe's configure then fails with 7.
  Data is in `out/raw-cal/`.

Checks of the adapter values in the results:
- Sensor gain follows the ISO (ISO 320 → 3277).
- The Samsung `colorTemperature` is in kelvin (6100–6400 under a room lamp), so it is copied as
  is.
- The Samsung `gain` tag is not in the results, only `captureTotalGain`.

Black level (lens covered):

| ISO, exposure | Mean R / Gr / Gb / B (DN) | Pixels at 0 | Temporal noise (DN) |
| --- | --- | --- | --- |
| 100, 33 ms | 0.34 / 0.36 / 0.37 / 0.36 | 72% | 0.64 |
| 800, 33 ms | 1.08 / 1.34 / 1.33 / 1.13 | 50% | 1.6 |
| 3200, 33 ms | 4.4 / 5.3 / 5.3 / 4.6 | 43–51% | 6.3 |

The black is 0. The ISP subtracts it and clips at zero, so half the pixels read 0 and the mean
is the positive half of the noise. Publishing 0 is right. The clipping lifts the shadow mean a
little (towards green at high ISO); RAW with a pedestal and no clipping is left for the ISP step.

Lens shading:
- Two failed tries:
  - a lamp through paper held at an angle left a 30% light slope;
  - a white PC screen lost 85% at the left and right edges (the LCD's viewing angle).
- What worked: the lamp straight ahead through 2–3 sheets of paper, at 0° and 180°.
- `flatfit` fits `log(mean) = a + b·x + c·y + p1·r² + p2·r⁴ + p3·r⁶` per channel over 64×48
  blocks, separating the light (plane) from the lens (radial). The light slope was 1–5%, and the
  residual 1–1.7% rms.
- The two orientations agree: green corner 1.80 and 1.78, side edges 1.55 and 1.54, top/bottom
  1.37 and 1.35. The map is their geometric mean, 17×13 points.
- Final corner gains: R 1.84, G 1.79, B 1.86. Side edges: 1.62 / 1.54 / 1.57. Top/bottom:
  1.43 / 1.36 / 1.37.
- The map is published as `result` for Samsung cameras 0 and 20, with
  `android.lens.info.shadingMapSize` 17 13. The conf parser reads lines of any length for it.
  Camera 20 also gets the wide map while its tele is active; the tele map (Samsung 52) is still
  to measure.

Noise (`flat`, the variance of the difference of two frames against the mean, normalized to
1023):

| ISO | S | O |
| --- | --- | --- |
| 50 | 8.0e-5 | 9e-6 |
| 100 | 1.75e-4 | 1.0e-5 |
| 250–320 (lamp, auto) | 1.9–2.0e-4 | 7e-5 |
| 400 | 7.1e-4 | 3.6e-5 |
| 1600 | 2.5e-3 | 1.7e-4 |
| 3200 | 5.3e-3 | 2.1e-4 |

S ≈ 1.7e-6 × ISO. The ArcSoft plugins do not read `noiseProfile`; it is kept for our Raw2Yuv.

## Calibration of the tele (Samsung 52, 08/12/2026)

- RAW16 works at 4864×3648, GRBG, white level 1023. The probe now prints the sensor's CFA, white
  level and pixel array.
- Same procedure as the wide: light slope 2–3%, residual under 1%.
- The two orientations agree: green corner 1.69 and 1.65.
- Map (geometric mean): corner gains R 1.77, G 1.67, B 1.69; side edges 1.48 / 1.41 / 1.43;
  top/bottom 1.29 / 1.26 / 1.25. A milder fall-off than the wide's, as expected for a narrower
  lens.
- In the conf as `result 52`. It is used only when Samsung 52 is opened alone; camera 20 still
  gets the wide map.
- Noise at ISO 250–800 (auto): S 4.5–4.8e-3, O 1.4e-4. That is more than the wide at the same
  ISO: smaller pixels, and the auto exposure ran at a higher ISO.

## Calibration of the front (Samsung 1) and the final maps (08/12/2026)

- RAW16 works at 3648×2736, GRBG, white level 1023. One RAW buffer was lost in the first run;
  the later runs had no errors.
- The first front capture was brightest at the edges: the phone's screen was on, and its light
  reached the paper around the punch hole. With the screen off (`input keyevent 223`; the probe
  keeps working) it behaves like a lens, brightest in the centre.
- The plane of the fit kept its sign at 0° and 180° (x +0.12 and +0.17). That tilt belongs to
  the camera (an off-centre optical axis, or the display glass around the hole), not to the
  light.
- The three maps are therefore rebuilt from the 0/180 pair:
  - lens part: the mean of the two planes plus the mean of the radial terms;
  - light part: half their difference, dropped;
  - gain 1 at the brightest grid point.

| Camera | Lens tilt x, y (log per half width) | Green corners TL / TR / BL / BR | Side edges L / R | Top / bottom |
| --- | --- | --- | --- | --- |
| Wide (0, 20) | +0.01, −0.03 | 1.77 / 1.73 / 1.85 / 1.81 | 1.56 / 1.52 | 1.33 / 1.39 |
| Tele (52) | +0.025, −0.014 | 1.69 / 1.61 / 1.73 / 1.64 | 1.45 / 1.38 | 1.24 / 1.27 |
| Front (1) | +0.15, +0.007 | 1.66 / 1.24 / 1.64 / 1.23 | 1.50 / 1.12 | 1.22 / 1.20 |

- Red and blue fall off differently from green, so the maps also correct colour shading. At the
  front the blue tilts half as much as the other channels (+0.078).
- Checked on the phone: Samsung 0, 20 and 1 load 8 result values (map and size included).
## Calibration of the ultra wide (Samsung 2, 08/12/2026)

- RAW16 works at 4032×3024, GRBG, white level 1023.
- The first capture was unusable: one side of the field read 21–30% against 60–68% on the
  other, with 12% residual. The paper did not cover the ~120° field. A retry with 3–4 larger
  sheets and the phone closer to the lamp gave a 3–6% light slope and a 3% residual.
- Its fall-off levels off at 55–66% past half the radius. The plateau sits at the same place in
  sensor coordinates at 0° and 180°, so it belongs to the camera. The radial polynomial smooths
  it away: the fitted map differs from the measured one by up to 10%, against 6% on the wide.
- So the ultra wide uses the measured map: the geometric mean of the two `flat` maps, which
  cancels the light's tilt, with each channel's gain set to 1 at its brightest point.
- Green corner gains 1.55 / 1.79 / 1.77 / 1.90 (TL, TR, BL, BR); side edges 1.52 / 1.73;
  top/bottom 1.42 / 1.45.
- In the conf as `result 2`. On the phone, camera 2 loads 8 result values.
- Every lens now has a map. The probe runs were all at 30 fps with no errors, except one lost
  front RAW buffer.

## Per-lens values on the seamless zoom camera (Samsung 20, 08/12/2026, on the device)

Camera 20 takes each frame from one sensor (wide 0, tele 52, ultra wide 2), so the frame result
needs that sensor's map and characteristics.

- The Samsung HAL never fills `android.logicalMultiCamera.activePhysicalId`. A dump of every
  result entry at several zooms (new probe option `--results N`: all entries of results N to N+3)
  found the sensor in `samsung.android.control.runningPhysicalId` (0x8000003e, a string: `"0"`
  at 1x, `"52"` from about 1.6x). It sits in the same partial result as
  `android.sensor.exposureTime`, where the adapter adds the `result` values.
- At start-up the provider reads the logical camera's `android.logicalMultiCamera.physicalIds`
  and resolves the `result`/`derive` statements of each physical camera against that camera's
  own characteristics. It logs "camera 20: physical camera N has its own result values".
- Per frame result, the session takes `activePhysicalId` if present, else `runningPhysicalId`,
  and adds that physical camera's values instead of camera 20's own. It logs each change
  ("active physical camera 52"). Without either key, camera 20's own `result 20` lines (the wide
  map) still apply.
- On the phone (kit): zoom 1 gives the wide map (first point 1.802 1.771 1.777 1.840), zoom 1.8,
  3 and 5 give the tele map (1.805 1.690 1.693 1.722). A sweep 1 → 5 → 1 in one session switched
  0 → 52 → 0; 150/150 frames at 29.6 fps, no errors.
- The ultra wide is not reachable through camera 20 yet (the adapter clamps the app zoom to 1x
  and up), but its map is resolved the same way for when it is.

## Auto super night in the photo mode (09/12/2026, in the kit)

The HyperOS app on nezha has no night mode and no night toggle
(`com.mi.device.Nezha.isSupportedSuperNightScene` is false). Its super night ("SE") runs inside
the photo mode on its own, when the scene detector reports a dark scene. Here the whole chain
works on the device: a dark scene in the photo mode takes a RAW16 burst, runs it through the
ArcSoft super night plugin and our GPU Raw2Yuv, and saves the JPEG.

What each piece does:

1. **App switch.** The conf sets `MIVISuperNightSupportMask` 0x10001 (photo module 163, on) and
   lists `xiaomi.ai.misd.SuperNightCaptureExpTime` and `xiaomi.ai.misd.NonSemanticScene` as
   request/result keys (`request` statement). The app turns the feature on only for listed keys
   (`n9.e.L1`, `n9.d.S0`).
2. **Scene detector stand-in.** There is no Xiaomi scene detector here. The `night` statement
   derives the state from the Samsung AE: exposure ms × ISO / 100 at or above `<enter>` (1500)
   is night, and it stays night until the value falls below half of that. The frame result then
   carries `NonSemanticScene` night, `SuperNightCaptureExpTime` (2000 ms) and
   `xiaomi.supernight.checker`.
3. **Burst length.** The MIVI super night photographer (type 3) takes its frame count from
   `xiaomi.supernight.checker`, 72 bytes of int32:

   | Offset | Field |
   |---|---|
   | 0 | frame count |
   | 4..36 | EV of each frame (8) |
   | 36..68 | unused (8 words) |
   | 68 | sum of the exposures, ms |

   The app reads it the same way (`ma/E`). Without it the photographer fails with "frameCount is
   0". The adapter fills it from `night <id> <enter> <ms> [<frames> [<ev>...]]` (default 6
   frames at EV 0) and zeroes it on a bright scene.
4. **Policy.** The policy reads the super night capability and the scene state only in a mode
   whose stream configuration has FeatureMask bit 8 (256): `initSupernightCapabilities`,
   `updateSuperNightStatus` (`NonSemanticScene` {3, 256} = SE, {3, 512} = ELLC). rodin's photo
   mode (RearSat, 501) has it; ours is the single rear camera mode (`Single`, 17) and does not.
   `scripts/micam_stack.sh` adds the bit to the modes in `night_se_modes` (`Single:0`).
5. **RAW16 stream.** The photographer needs a RAW16 internal stream ("internal streams is null"
   without it). `raw_signatures` keeps format 32 in `Single:0` (usage 0x20033) and in the
   photographer formats of its roles. `mivistreamformat.json` is unchanged.
6. **Graph.** The engine picks the graph file by operation mode, one pipeline per file. The
   single photo mode (0x8005) keeps `frontsinglesnapshot.json` (`FrontSingleSnapshot`) for the
   burst too; `rearsupernightsnapshot.json` (`RawSuperlightSnapshot`, 0x800a) is never chosen.
   `micam_stack.sh` grafts the RAW chain of the night graph into the photo graph:
   `SourceBuffer:0 → RawSuperlightInstance → virtualInstanceRawToGainmap → Raw2YuvInstance →
   swjpegInstance1:0`. The join is the JPEG encoder because the engine bypasses the plugins that
   are off for the shot (filter, flip, movie effect, watermark) along their first input link
   only. A RAW link into the filter was left dangling and the engine aborted in
   `getOutputLinks` ("cannot found instance FrontSingleSnapshot_FilterInstance0").
7. **Branch cut.** The engine does not prune a branch whose source port got no image, so the
   JPEG encoder waited forever for both inputs. Our `libmialgoengine_custom.so`
   (`disablePortSelect`, key `<pipeline>_<instance>`, `{port, output}`) now cuts one branch per
   shot from `xiaomi.supernight.raw.enabled`:
   - night: `virtualInstanceBssToGainmap` input 3 and `MfnrInstance` output 0;
   - normal: `RawSuperlightInstance` input 0 and `Raw2YuvInstance` output 0.
8. **Adapter.** `stillChroma` (the NV21 → NV12 swap of the photo frames) skips RAW and BLOB
   streams; it used to run on the RAW16 still frame.

On the device (kit binds, logs `out/raw-dev/night6` … `night18`):

- Dark scene: SN photographer, 6 RAW16 frames, the ArcSoft plugin, our Raw2Yuv on the Mali-G77
  (42–254 ms), the software JPEG encoder; JPEG saved (197 KB).
- Bright scene with the same stack: MFNR photographer (9), JPEG of 6 MB. The normal photo is
  unchanged.

Not solved yet:

- `ARC_TFRSN_Process` returns −45 (`clCreateKernel` / `Ocl_BuildProgram` −45). The plugin then
  passes one frame through, so there is no multi-frame fusion; the photo is a single developed
  RAW. This cannot be fixed on this GPU (see "Why the ArcSoft super night cannot run on the
  Mali-G77" below).
- The plugin also warns about missing metadata: black level read as 1025, bits per pixel 14,
  bayer pattern not found, no `XIAOMI_COLOR_CORRECTION_TRANSFORM`, no TNC info and no
  `xiaomi.ae.average.frame.luma`.
- The night photo has no filter and no watermark (the join skips them).
- EV and frame count are not tuned (6 frames at EV 0).
- The core log fills the logcat buffer within a shot: record with a continuous `adb logcat`.
- Nothing is in an image; the repo conf maps the main camera to Samsung 20, the kit test used
  Samsung 0.

### Why the ArcSoft super night cannot run on the Mali-G77 (09/12/2026)

Offline analysis of `libarcsoft_turbo_fusion_raw_super_night.so` (ArcSoft TurboFusion RAW Super
Night 7.8, disassembly in `out/analysis/arcsoft-sn/`) and a device test:

- Its OpenCL module (`TURBOHDR_CL`) builds 99 programs from **precompiled binaries only**: no
  OpenCL C source, no SPIR-V, no LLVM bitcode in the library or in the binaries.
- It picks the binary table from `CL_DEVICE_VENDOR`/`CL_DEVICE_NAME` (function at 0x173e9xx):
  "Qualcomm" → type 4, Adreno binaries (one table for Adreno 740/730/C500, one for 612–660);
  "ARM" → type 5, a Mali table (`CLCC`/`MBS2` containers) plus
  `-cl-arm-non-uniform-work-group-size`; "Samsung" → 3; "Intel" → 1. The Mali-G77 reports
  "ARM" and gets the Mali table.
- Those Mali binaries are `MBS2` version 44 for hardware id `VEHW` 0x1e. The phone's driver,
  `OpenCL 3.0 v1.r38p1-01bet0-mbs2v41`, expects version 41, and a kernel it builds itself carries
  `VEHW` 0x10. The driver prints "Binary version (44) differs from expected (41)", yet
  `clCreateProgramWithBinary` and `clBuildProgram` return 0; `clCreateKernel` then returns −45
  (`CL_INVALID_PROGRAM_EXECUTABLE`).
  Reproduced with `out/analysis/arcsoft-sn/cl_bintest` (kernels `Knl_PPG_Merge`,
  `Knl_PPG_InterG`, `Knl_PPG_InterB0`); the Adreno tables are refused outright (−42).
- The binaries hold only machine code (`EBIN`/`OBJC` sections) for a newer Valhall generation
  (rodin's Mali-G720), so they can neither be rebuilt nor run here. Patching the version would
  feed another GPU's instructions to the G77.
- The same library also carries 406 neural-network kernels, compiled only for driver r49p1
  (`*_arm64_mali_{valhall,ttix,tkrx,bifrost}_r49p1`), with the same problem.

Follow-up tests the same day (owner's request), `out/analysis/arcsoft-sn/`:

- `VEHW` is not a hard GPU check. The library's three `MBS2` v41 programs (the `Proc*` kernels,
  `VEHW` 13, 23 and 28, none equal to the G77's 16) load and create kernels on the G77, and our
  own kernel built here gives the right result (1024 of 1024 values) with its `VEHW` changed to
  30 or 13 (`cl_bintest -r`). Each `MBSX` block in a container is one kernel, not one GPU.
- With the version word of every `MBS2` block changed from 44 to 41 (1866 blocks, a kit-only copy
  of the library, never committed), the super night kernels are created (`Knl_PPG_Merge`,
  `Knl_PPG_InterG`, `Knl_PPG_InterB0`: 0 instead of −45).
- In a night shot with that copy (logs `out/raw-dev/night20`, `night21`), the plugin gets past
  the kernels and fails the next step: `CL_MEMORY_TYPE_ION_BUFFER failed! error code = -61`
  (`CL_INVALID_BUFFER_SIZE`) in `OclCreateMemPPG`, an `clImportMemoryARM` with
  `CL_IMPORT_TYPE_DMA_BUF_ARM` (properties at 0x207700, call at 0x173df18), then a null pointer
  read inside `ARC_TFRSN_Process` that kills the camera service.

Cause of the −61 and what follows (09/12/2026, logs `out/raw-dev/night23` to `night28`):

- A kit-only `libOpenCL.so` shim (`out/analysis/arcsoft-sn/clshim/`, forwards every `cl*`
  call to the Mali driver, logs `clImportMemoryARM` and walks the frame pointers on the first
  failure) showed the six imports are the six RAW16 inputs (dma-buf of 24387584 bytes each)
  with a requested size of **0**.
- The size is `rows * cols * 2` of a `tbv::Mat` bound by value into a `std::thread` task (the
  task's type name, decoded from its vtable at 0x1a3d6c0, lists the worker's arguments; the
  `Mat&` is the 8th). The task is created in `RawNightHDR_RGB_Run` (function 0x15b7de4, switch on
  a mode field at +200: 4/5 → 0x15be390). That `Mat` wraps the RGB output buffer from
  `alloc_rgb_buffer` (0x16484a0), and it stays empty when the buffer pointer is null.
- `alloc_rgb_buffer` allocates through `libarc.ion.so` → `DmabufHeapAlloc(…, "mtk_mm", …)`.
  This phone has no `/dev/dma_heap` and no `mtk_mm` ION heap (`DMABUFHEAPS: No ion heap of name
  mtk_mm exists`, `Arc_Ion_Create fd:-22`; these lines are only logged with
  `vendor.camera.arcsoft.ion.log`). The allocation fails, the code does not check it, and the
  empty `Mat` gives the size 0. With a kit-only `libarc.ion.so` whose heap name reads `system`
  (same length; legacy ION maps it to the system heap) the allocations succeed (up to ~276 MB)
  and every import is accepted.
- The next three null-pointer crashes are ArcSoft AI models compiled only for the MediaTek NPU
  (MDLA 5.3, `mcSuperNetMTK_NPU*`; the build strings name `mtk3852.tflite` and others): the
  sky/scene segmentation (`get_full_seg_label`, call at 0x15bb7b4, `enable_skyseg=1`), the
  auto scene detection (`ASD`, call at 0x15bb898) and the RGB AI denoise (`Arc_RGBDenoise_L2:
  mcSuperNetMTK_NPUCreateFromArray failed`, model 3852 from a per-mode table at 0x8e554, field
  +64 `use_hta_rgb` = 2). Zeroing the model index only switches it to another NPU-only model
  (3496). With the two calls replaced by `mov w0, #0` (kit-only copy) the shot completes
  without a crash: `RawNightHDR_RGB_Run` runs 676 ms, 20 imports succeed, and it returns
  **1001**, the RGB denoise having failed. The output RAW handed to our Raw2Yuv is all zeros
  (mean 0, max 0 in three 512 KB samples), so the photo is empty.
- The plugin also feeds zero sensor and ISP gains, ISO 0, lux 0 and a zero colour matrix:
  the tags it reads (`xiaomi.ae.average.frame.luma`, `XIAOMI_COLOR_CORRECTION_TRANSFORM`,
  `XIAOMI_SUPERNIGHT_TNC_INFO`, the MTK gains) are not produced by the Samsung side.
- Every test copy was unmounted afterwards; the device runs the original libraries
  (`d735477b…`, `libarc.ion.so` `a7222b50…`). Note for the kit: a file bind under
  `/odm/lib64` (itself a bind of `odmlib/`) propagates to `odmlib/`, and one `umount` per path
  does not remove the stacked copies; unmount every listed mount point until none remain.

So the ArcSoft super night needs the MediaTek NPU for three of its stages, one of them (the RGB
denoise) without a fallback, on top of the version patch for its GPU binaries. The night burst
needs a fusion of our own in place of the ArcSoft node.

### Pass-through Neuron runtime: the night shot completes (09/12/2026, kit)

The owner asked for the "fake NPU" test: does the rest of the ArcSoft pipeline give a photo when
its MediaTek NPU stages run nothing. `plugins/neuron/neuron_passthrough.cpp` builds our own
`libneuron_runtime.8.so` (`scripts/micam_adapter_build.sh`, published in `test/`, never installed
by the port; the kit copies it into its `odmlib/`, which is `/odm/lib64` in the camera service):

- ArcSoft looks up 28 `NeuronRuntime_*` entry points with `dlsym` (first
  `/vendor/lib64/libneuron_runtime.8.so`, then `/odm/lib64/`) and calls 11: `create`, `clone`,
  `loadNetworkFromBuffer`, `getVersion`, `setQoSOption`, `getInputSize`, `getOutputSize`,
  `setInput`, `setOutput`, `inference`, `release` (GOT slots mapped from the loader at 0x1a347c0).
- Its run routine (0x1a3414c) keeps the model's tensor table in x19 while it asks for the sizes:
  inputs at +4 (count), type +20+56i, dimensions +44/+48/+52+56i, buffer +64+56i; outputs at +8,
  type +356+56j, dimensions +380/+384/+388+56j, buffer +400+56j. It passes the size the runtime
  answers straight to `setInput`/`setOutput`, and dequantizes 8-bit outputs (type 116) itself.
  Our size getters are naked trampolines that hand x19 to C, which reads the table with
  `process_vm_readv`; `inference` copies each input to the output of the same shape (zeros when
  none matches). Everything is logged under `hyos_neuron`.
- The programs are ArcSoft containers (`ArcNPU` header, then the MediaTek DLA of
  `neuropilot-sdk-premium-8.0.2`); the IO shapes are not readable without the DLA format.

Round n26 (v41 library with its NPU calls, `system` ION heap, OpenCL shim, our runtime; logs
`out/raw-dev/night29`): the six RAW imports pass and `RawNightHDR_RGB_Run` starts. One program
runs (`cfeef66c`, 467336 bytes; input and output 3 x 544 x 544, type 50, twice on two threads),
and its **input is all zeros**. Right after it the camera service dies on a null pointer in the
ArcSoft post-processing at 0x181b380 (`[x0]` of its model object, below the call at 0x15bb7b4, the
sky segmentation of the earlier tests): ArcSoft state, not our data.

Round n27 (same, with the `noseg` copy that skips that call; logs `out/raw-dev/night30`): the
program runs again (zeros in, zeros out), `RawNightHDR_RGB_Run` takes 3553 ms and returns **0**
(1001 before, when the RGB denoise failed), `ARC_TFRSN_Process` returns 0 with the output rect
(8, 4, 4024, 3020), and the photo goes through our Raw2Yuv and swjpeg: JPEG of 4032x3024 and
10.8 MB (the earlier night attempts gave 161–197 KB). Measured on 84672 samples: luma mean 5.9
(sd 4.5, max 24 of 255), RGB means 10.3/3.3/7.6, 72 % of samples below 8. This first looked
like a real but very dark image; the rounds below showed it is not (the RAW ArcSoft hands on
holds no image, our Raw2Yuv amplified a fixed residue).

Every test mount was removed afterwards (stacked binds: unmount every listed point, including
`odmlib/`); the service runs the original libraries again.

### Feeding the metadata, and why the output stays empty (09/12/2026, kit)

The owner chose to pursue the ArcSoft path. What the plugin reads, from `getRawType` and
`getRawInfo` (`rawsuperlight_turbofusion.dis`):

- **Bit depth** comes from the engine's `MiaRawFormat` (14 on this stack), not from a tag;
  `getRawType` only maps 12–16 bits to an ArcSoft RAW type.
- **Black level** comes from a table inside the plugin (`getBlackLevel`, 0x1a890): eleven
  {gain, black[4]} rows per rodin camera mode (`[this+10076]`, 20701 here), picked by sensor ×
  ISP gain; about 1024 at 14 bits. No tag overrides it. Our 10-bit RAW with the black already
  removed (0..1023) falls entirely under it.
- **Bayer pattern** from `xiaomi.sensorinfo.colorFilterArrangement` (without it, pattern 8 and
  "Failed to get sensor bayer pattern"); **gains** from the MediaTek ids 0x80060010/0x80060011,
  **lux** from 0x80060012; **white level** from `xiaomi.supernight.brightlevel`.
- **Colour matrix**: `XIAOMI_COLOR_CORRECTION_TRANSFORM` is MiMetadata id **0x910000ba** (built
  in a register, which is why the tag script listed it as "?"), nine num/den pairs.

Adapter changes for this (built, kit only):

- `rawscale <id|*> <mul> <add> <max>` rewrites each RAW16 frame in place before it goes back to
  the core (`stillRaw`, `scaleRaw16`; 6–15 ms per 4032x3024 frame). `rawscale 0 15 1024 16383`
  turns our RAW into MediaTek-like 14-bit RAW with a black of 1024.
- `derive` can now write rational tags (denominator 65536), so
  `derive * <0x910000ba tag> android.colorCorrection.transform 1` hands ArcSoft the Samsung
  per-frame matrix.
- The kit conf (`out/raw-dev/night33/hyos_micam_meta.conf`) is the RAW section of the repo conf
  with black 1024, white 16369, `rawBpp` 14, the rawscale line and the matrix.

Rounds n31–n33 (logs `out/raw-dev/night31` … `night33`): ArcSoft now logs black 1024/1025,
white 16369, bayer 1, sensor gain 32 (ISO 3200), ISP gain 1, the white balance gains in bayer
order, the 17x13 lens shading map and, in n33, the Samsung matrix. `RawNightHDR_RGB_Run` returns
0 (2.5–4.3 s). The output is still empty: the RAW it hands to our Raw2Yuv has max 8 of 16383,
and the n31 and n33 outputs are **byte-identical** (different scenes, gains and matrices); the
n27 output has the same pattern. The AI program's input (3 x 544 x 544, plain memory: the
`BufferAttribute` fd is -1) is all zeros too.

The cause is the GPU code. A test tool (`out/analysis/arcsoft-sn/knltest/cl_knltest.c`: loads
one kernel binary, finds the pointer arguments from `clSetKernelArg` refusing an int with −51,
fills every buffer with a known pattern, runs it) on `Knl_PPG_Merge` (the version-patched v41
binary, 9 arguments: 5 buffers, 4 ints) leaves **every buffer zeroed, inputs included**, in 1D
and 2D, whatever the sizes; no GPU fault is logged. Our own kernel through the same tool and
`cl_bintest -r` gives the right values. Earlier the driver had logged `INSTR_INVALID_ENC` for
these binaries. The kernels are machine code for a newer Valhall Mali (rodin's G720); with the
version word patched they load and run on the G77 but do not compute. There is no source or IR
in the library to rebuild them.

So the ArcSoft super night cannot work on this phone, with or without its NPU stages: every GPU
stage (99 programs) would have to be rewritten. The super night stays on our own fusion
(Next steps 1). The adapter's `rawscale` and rational `derive` stay (harmless when unused) for
the other RAW plugins, which have the same 14-bit expectation.

Every mount of these rounds was removed afterwards; the device is back to the adapter of
before the rounds (`3b587f41`), the `night3` conf and the original ArcSoft libraries
(`d735477b…`, `a7222b50…`).

## Our own RAW burst merge in place of the ArcSoft node (09/12/2026, kit)

`RawSuperlightInstance` now runs our `com.xiaomi.plugin.hwproc`
(`plugins/hwproc/rawmerge.{h,cpp}`, CPU):

- **How the engine feeds the node** (read from the ArcSoft runs): one RAW16 frame per
  `processRequest`, the output buffer on the first call only, and the burst length in the
  frame metadata `xiaomi.multiframe.inputNum` (the string is in the ArcSoft plugin). ArcSoft
  merged on the last call; ours does the same. It copies each frame (the engine releases the
  inputs after the call), writes the stored output on the last one, and on a flush or a new
  burst merges whatever arrived, so a short burst still gives a photo. A RAW16 node with
  `inputNum` 1 or absent keeps the old pass-through.
- **Merge:** everything is on 2x2 Bayer quads, so a shift of whole quads keeps the colour filter
  phase:
  1. A square-root 8-bit guide of the quad sums.
  2. The sharpest frame (Laplacian on the 1/4 guide) as the reference.
  3. Global alignment of ±128 px on 1/16, refined on 1/4.
  4. 64 px tiles refined ±2 on 1/4, then ±3 quads.
  5. Noise per square-root brightness bin, from the aligned quad differences, capped by an
     estimate from the reference alone. Without that cap, a misaligned frame inflated the
     thresholds and was merged in.
  6. A weight per quad, 1 below 1.5σ and 0 above 4σ.

  The output stays RAW16 with the input levels (no extra bits yet).
- **Graph:** `scripts/micam_graphs.pl` renames the super night node of the `--raw` pipelines
  to `com.xiaomi.plugin.hwproc` and keeps the instance name, so the engine pruner's
  `RawSuperlightInstance` rules hold. `scripts/micam_stack.sh` no longer ships the ArcSoft
  plugin.
- **Host test:** `tests/rawmerge_test.cpp` runs in `micam_adapter_build.sh`. A dark GRBG scene,
  6 frames with offsets, one blurred and one with a moving square. Results:
  - reference found;
  - offsets within one quad;
  - noise 2.17x lower;
  - no ghost;
  - CFA phase kept.

  With dumps as arguments it merges device bursts on the PC (`BLACK`, `WHITE` env).

First kit run (n40/n41, 09/12/2026; adapter `3b587f41`, conf `night3`, native 10-bit RAW;
hwproc `db0a18a1`):

- **Burst:** a dark scene in the photo mode took the 6-frame burst; the node kept 6 of 6 and
  merged in 436 ms.
  - Reference: frame 4.
  - Median offsets: up to 8 px (handheld).
  - Mean weights: 0.97.
- **Development and save:** the GPU Raw2Yuv developed the result in 811 ms, and the JPEG was
  saved (13 MB).
- **Noise on the dumps** (`out/raw-dev/night41`; same-colour second difference, robust σ):
  12.1 DN in a single frame against 4.8 DN merged. That is 2.5x, the √6 of six frames. The
  per-colour means were unchanged.
- **Signal level:** the RAW is very low: means 12–18 DN of 1023, minimum 0. The frame metadata
  has no black level for the plugin (it read 0), so the Samsung RAW seems to arrive with its
  black already removed. The same burst also has no Bayer order or shading map in its metadata
  (Raw2Yuv used its defaults).

## Night exposure and development gain (09/12/2026, kit n42/n43)

Two changes for the dark result above:

- **Sensor exposure** (adapter): a new conf statement,
  `nightexp <camera|*> <gain> <max ms> <max ISO>`. When the scene is dark and a request carries
  the RAW16 stream, the night burst frames go to manual exposure (`AE_MODE` OFF):
  - The target is the last auto-exposure frame's exposure × ISO, times the gain.
  - The exposure time rises first, up to the limit; the ISO takes the rest, up to its limit.
  - `FRAME_DURATION` follows the exposure.
  - The request after a manual frame resends the full settings (`resend_`), so the preview
    returns to auto exposure. camera3 repeats the last settings on a null request.

  Code: `config.{h,cpp}` (`NightExposure`), `session.{h,cpp}`, `provider.cpp`. Checked by
  `config_test`. The module conf and the kit use `nightexp 20 4 200 3200` (kit: camera 0).
- **Development gain** (hwproc Raw2Yuv): the node measures the mean linear green (every 8th row
  and column), then sets the gain g that brings it to 0.15, capped at 16×. The gain goes
  through the tone curve sRGB(g·x / (1 + (g−1)·x)): it lifts the shadows and its soft shoulder
  keeps the highlights from clipping.
- **Exposure filter in the merge** (`rawmerge.cpp`, step 0):
  - The merge leaves out frames whose mean level is off the burst's median frame by more than
    `kExposureTolerance` (1.35×). The log shows each frame's level and how many were left out.
  - Why: in n42, the first burst frame was still at the preview exposure (the Samsung HAL's
    reprocessing had already picked it). Being the sharpest, it became the reference.
    - Frames 1–5 (2.6× brighter) "aligned" to false offsets of ~150 px.
    - Their weight fell to 0.61.
    - The merged mean fell to 28 DN.
  - Host test: a sharper frame at 0.4× the level is left out, and the reference is a sharp
    frame of the burst.

Kit results (adapter `14a41279`; hwproc `135426dc` in n42, `c9fab467` in n43):

| | n41 | n42 | n43 |
|---|---|---|---|
| RAW mean per frame (G) | 12–18 DN | 19 (frame 0), ~50 (frames 1–5) | 44–49 DN |
| Merge | 6 frames, weight 0.97 | reference = preview frame, weight 0.61 | 6 frames, 0 left out, weight 0.96, 549 ms |
| Noise σ: single → merged | 12.1 → 4.8 | 13.3 → 9.1 | 15.7 → 6.7 |
| Development gain | none | 6.25 | 3.80 |
| Developed luma (mean / median / p99) | 35 / 35 / 71 | 99 / 99 / 167 | 100 / 104 / 186 |

The owner judged n43 good, with improvements left for later.

The 200 ms frames measure less sharp than a 60 ms frame (Laplacian ~27 against 56). The hand
moved 8–16 px between frames, so part of that is motion blur inside each frame. A shorter
limit (about 100 ms with ISO up to 6400) is the first thing to try.

## Camera 20: no RAW capture, the night on the YUV burst (23/12/2026)

The RAW tests of 08-10/12 ran in the kit on the Samsung camera 0 alone. The image's main camera is
camera 20, which the adapter opens as the Samsung camera 0 in its dual seamless zoom mode
(`fusion`: wide and tele in sync, the HAL's `operationModeCur(3)`). Tested on 0.4.1 (bind mounts):

- **The night never came.** For the two sensors in sync the adapter fixes the AE target range at
  30 fps (`fusionSettings`), so the preview exposure stops at 33 ms, and ISO stops at 3200 (the
  sensors' maximum): exposure ms × ISO / 100 reaches ~1066, under the 1500 of the `night`
  statement. Lowered to 900 (the AE near its limit), the night state came on (level 960).
- **Any RAW capture aborts the HAL.** The super night burst (RAW16, 120 ms) and a 2x photo (the
  RAW super resolution from 1.5x) both killed the camera service:
  `ASSERT(m_captureStreamThreadFunc[25975]):reprocessing fail!!! pipeId 209`, after
  `setDstBufferState ... Could not find entity, pipeID(203)` in `m_setupCaptureFactoryBuffers`. In
  this mode the HAL takes a request with a RAW buffer through its RAW capture with reprocessing
  (`PROCESSED_ALWAYS_REPROCESISNG`), whose frame factory has no entity for the output. The anchor
  buffer next to the RAW one was a first suspect: the adapter no longer adds it to a RAW request,
  and the abort stayed. The RAW HDR burst (app HDR on) takes the same path. So the 0.4.1 image,
  and the earlier ones with the same conf, lose the camera service on a zoomed photo.
- **Fix (conf and adapter):** on camera 20 the RAW super resolution threshold and the `hdr`
  statement are off, and the night is the YUV one: `nightexp 20 4 125 3200 yuv`. With `yuv` the
  night state stays in the adapter (the app sees a normal scene and never asks for the RAW super
  night), and in a dark scene the six still requests of the multi-frame photo (MFNR photographer,
  `zsl:0`, sent to the HAL as preview requests) go with manual exposure: 4x the light of the last
  auto-exposed frame, exposure up to 125 ms first, then ISO. Our hwproc `MfnrInstance` merges them;
  it now leaves out frames whose mean luma is off the burst's median frame by more than 1.2x (the
  sensor applies the new exposure a few frames late; `mfnr.cpp` step 0, host test
  `exposureFilter` in `tests/mfnr_test.cpp`).
- **Device:** dark scene (preview 33 ms, ISO 3200): six frames at 125 ms ISO 3200, merged in 2.7 s
  on the GPU, the photo's EXIF 1/8 s, mean red 66 against 9 for the same scene at 30 ms before;
  a 2x photo in the dark: saved, two frames left out for their exposure, no abort.
- RAW stays usable on single cameras (the kit's camera 0 tests). For camera 20 the processing goes
  on in YUV (the HDR below).

### Why camera 20 cannot capture RAW (23/12/2026, evening)

Reproduced without the app: `hyos_micam_probe --camera 0 --preview 1 --size 1440x1080 --yuv 1 --raw 1 --yuvsize
4032x3024` (camera 20, a RAW16 buffer in every request) gives the same `Could not find entity, pipeID(203)` and
failed requests. The probe's `Aborted` comes after FAIL, at process exit (see the MF still section of
`docs/micam-adapter.md`). The chain, read in `libexynoscamera3.so`:

- Reprocessing pipe ids are 200 plus the pipe index: 203 `PIPE_3AA_REPROCESSING`, 209 `PIPE_ISP_REPROCESSING`, 214
  `MCSC_REPROCESSING`, 232 `SYNC_REPROCESSING`, 233 `FUSION_REPROCESSING`, 239
  `BAYER_GDC_SRC_IMAGE_REPROCESSING`.
- `m_setupCaptureFactoryBuffers` gives the RAW buffer to pipe 203: the 3AA reprocessing writes the pure bayer.
- `ExynosCameraParameters::getReprocessingBayerMode()` (0x1e6a84) returns 1 pure always, 2 processed always, 3 pure
  dynamic or 4 processed dynamic. The pure or processed choice comes from `getUsePureBayerReprocessing()` (0x1dfa94).
  For a third-party client it is pure unless configuration mode 23 or 3 is on. On camera 20 the HAL logs `bayer usage
  is changed (1 -> 0)` for its three sensors, so processed. A processed capture frame starts at the ISP and has no
  3AA reprocessing entity, so the RAW buffer has nowhere to go and the request fails (in the app, the
  `reprocessing fail!!! pipeId 209` ASSERT).
- **Forcing pure crashes the phone.** A test copy with both mode checks skipped (0x1dfb9c and 0x1dfbb8 made
  unconditional branches, sha256 `16ac7e5e…`) ran the same probe. The phone rebooted with a kernel panic:
  `reset_reason` KPON, and the bootloader's summary reads `PANIC = DDK/RTA ASSERT` (the camera ISP firmware asserted).
- **Likely reason.** The ISP has three 3AA instances (`exynos-is-30*`, `31*`, `32*`) and one ISP (`i0*`). The seamless
  zoom camera streams its sensors through the 3AAs, so a pure bayer reprocessing has no free 3AA for its M2M pass,
  and the HAL reprocesses the 3AA's processed bayer from the ISP on.
- **Conclusion.** RAW on camera 20 would need the HAL to hand the RAW stream from the sensor's own dump (the CSIS VC
  nodes) instead of the reprocessing. That is not a switch. Camera 20 keeps the YUV night and HDR; RAW stays on the
  single cameras.

## The YUV HDR on camera 20 (23/12/2026)

The RAW HDR burst aborts the HAL on camera 20 (section above), so its HDR follows the HDR+ idea
(S. W. Hasinoff et al., "Burst photography for high dynamic range and low-light imaging on mobile
cameras", ACM TOG 35(6), 2016; our own simpler version) on the YUV the ISP gives:

1. **Adapter** (`hdr 20 6 -16 -16 -16 -16 -16 -16 yuv`): the app is not told of an HDR scene (no RAW
   HDR burst). nezha's app offers HDR off and automatic only; its "HDR A" reaches the requests as
   `xiaomi.hdr.hdrChecker.status` 2. With the HDR not off, at the first still request of a burst the
   adapter reads the newest preview the ISP wrote (the anchor buffer, `anchorClippedShare`): with 2 %
   or more of it blown (luma 250 and up, every 8th row and column) the six frames of the multi-frame
   photo go 1.6 EV under the auto exposure (ISO kept), and each frame's result carries
   `xiaomi.hyos990.hdrGain` (float, 3.03 here: the light it lacks). A dark scene stays with the night.
   Test switch: `/data/vendor/camera/hyos_hdr_force` takes every such burst as HDR.
2. **hwproc `MfnrInstance`**: merges the burst as usual (less noise in the shadows of the short
   frames), then, when the reference frame carries a gain, gives the light back with
   `plugins/hwproc/yuvtone.{h,cpp}`: the linear luminance (inverse sRGB) on a grid of 32-pixel cells,
   an edge-preserving base layer (self-guided filter of the log luminance, as `localtone.cpp`), a
   gain per cell of `shoulder(base, g) / base` with `shoulder(v, g) = g·v / (1 + (g − 1)·v)` (the
   dark regions get the whole gain, the bright ones less: the highlights roll off instead of
   clipping), each pixel times the gain of its place back through the sRGB curve, and the chroma
   scaled with its 2x2 block's luma (the hue stays).
3. **Host test** (`tests/yuvtone_test.cpp`, in `micam_adapter_build.sh`): a scene with a dark room, a
   window that the normal exposure blows out entirely, and a red patch, encoded as the ISP's YUV at the
   normal exposure and 1.6 EV under it. After the tone: room luma 55.4 against 56.2 at the normal
   exposure, window 0 % clipped (100 % at normal) with its texture (spread 10.1 against 0), red hue
   108.0° against 108.3°, 4 ms for 1024x768.
4. **Device** (bind mounts, HDR forced by the test switch in the dark scene, the night threshold raised
   in a test conf so the HDR could run): six frames at 11 ms ISO 3200 (auto 33 ms), merged in 2.8 s on
   the GPU, the tone (gain 3.03, luma 6.6 → 18.1) in 81 ms, photo saved. With the real conf in the
   dark, the night wins over "HDR A".

Still to do: a real HDR scene (the room here had no light), the 2 % threshold and the -1.6 EV, and
whether the Samsung ISP's own live HDR (`SAMSUNG_ANDROID_CONTROL_LIVE_HDR_MODE` 2 in the requests)
already holds some highlights.

## Next steps

1. Night tuning: the exposure limits (blur against noise), extra bits in the merged output,
   and the Bayer order and shading map for the night frames' metadata. Then the merge on the
   GPU, reusing the OpenCL set-up of `raw2yuv_cl.cpp`.
2. Filter and watermark on the night photo (join further down, or a second pruner rule).
3. EV/frame tuning, and maybe the policy's ELLC and the super night icon.
4. The other RAW plugins (RAW HDR, SR) one mode at a time, as `raw_signatures` and
   `raw_pipelines` allow.
