# HyOS990 vibrator HAL (Cirrus CS40L25, cs40l2x)

Source: `modules/exynos990/vibrator/`, built by `scripts/vibrator_build.sh` (group `vibrator`),
installed by the `vibrator/` part of `port/vendor/LineageOS`; HyperOS haptic
properties in `platforms/exynos990/port/product/HyperOS haptics`. Started on 02/12/2026; **tested and calibrated on the device on 02/12/2026** (see "Calibration").

## Why

The LineageOS Samsung vibrator HAL exposes 5 effects, no primitives and no frequency control, and
HyperOS had none of its `sys.haptic.*` properties (motor `linear`, version 2.0, effect per UI
event), so it used its plain-motor haptics. The CS40L25 firmware on the S20 family holds 143
waveforms (`num_waves`, `cs40l20.bin`); the driver plays one (`cp_trigger_index`) or a queue
(`cp_trigger_queue`: `wave.scale` entries and delays in ms, index `0xFFFE`), and reports each
waveform's length (`cp_trigger_duration`, samples at 48 kHz). Wavetable index = Samsung SEP haptic
index + 9 (+ 16 for SEP 119–124), as in the driver's `cs40l2x_index_mapping`.

## What the HAL does

- Effect table in `/vendor/etc/hyos_haptics.conf` (`effect <id> <wave> [scale]`,
  `primitive <name> <wave> [scale]`, `strength <level> <percent>`); durations read from the
  firmware at start, so tuning needs no rebuild. An optional argument replaces the file
  (calibration runs from `/data/local/tmp`).
- AOSP effects 0–5 and 21; HyperOS ids 6–9 and 11 (single pulses of 8.6–18.6 ms in the nezha
  `effectN.bin` PCM files, mapped to the Samsung click of the closest length); the 8 AOSP
  composition primitives on the Samsung SEP primitives of the LineageOS HAL (waves 10, 50, 135–140),
  played through the queue (`CAP_COMPOSE_EFFECTS`).
- Continuous vibration with amplitude (`intensity` 1000–10000).
- SELinux: `genfscon` for `cp_trigger_queue`, `cp_trigger_duration`, `num_waves` as
  `sysfs_vibrator`; the RC chowns them to system.

## Notes

- HyperOS's own effects are PCM streams played through Qualcomm PAL (`/odm/firmware/effectN.bin`),
  not available here; converting them into the wavetable would be a later step.
- Checked on the device on 02/12/2026 as root: `cp_trigger_duration` for all 143 indexes, and a
  three-wave queue played (three CS40L2X events about 90 ms apart).

## Calibration (02/12/2026, on the device with the user)

The HAL ran live from `/data/local/tmp` (`android.hardware.vibrator-service.samsung <conf>` after
`stop vendor.vibrator-default`) and the candidate waves were played straight on the chip
(`intensity`, `cp_trigger_index`, `enable` under `/sys/class/timed_output/vibrator/`), with the
`cp_trigger_duration` of all 143 entries listed first. HyperOS uses the HAL as expected: the Xiaomi
keyboard sends effect id 7 and SystemUI HEAVY_CLICK (5), both through `IVibrator.perform`.

| Effect | Before | Chosen | Candidates played |
|---|---|---|---|
| CLICK (0) and primitive `click` | 10 | 58 | 10, 15, 42, 46, 51, 58 (~14 ms) |
| DOUBLE_CLICK (1) | 14 | 122 | 14, 55, 122, 43, 90, 13 (~170 ms) |
| TICK (2) | 50 | 50 (kept) | 50, 8, 25, 32, 35, 88 |
| THUD (3) | 61 | 77 (50 ms) | 61, 5, 6, 89, 77 |
| HEAVY_CLICK (5) | 23 | 23 (kept) | 23, 11, 48, 81, 75, 92 (~20 ms) |
| HyperOS keyboard (7) | 41 | 9 (8 ms) | 41, 10, 31, 60, 9, 135 (played as triple taps) |

The user approved the result in daily use with the live HAL ("perfect"). POP (4), the HyperOS ids
6, 8, 9 and 11 and the other primitives keep the initial table. The framework logs `Invalid
frequency profile received from HAL` (no frequency control capability); harmless.

## How HyperOS drives the vibrator (25/12/2026, read from nezha OS4.0.7.0)

Decoded from `system_ext/framework/miui-framework.jar` and `miui-services.jar` (out/analysis/haptics) and the
nezha vendor/odm.

1. **What apps call.** AOSP `View.performHapticFeedback` goes through the Xiaomi hooks
   (`android.os.VibrationEffectStubImpl`, `VibratorStubImpl`); Xiaomi apps call `miui.util.HapticFeedbackUtil`:
   `performHapticFeedback(name)` reads `sys.haptic.<name>` = `effect,strength` (`keyboard=7,2`: effect 7,
   `EffectStrength` STRONG) and sends a prebaked effect; `performExtHapticFeedback(id | Uri)` takes an effect id or
   an HE file. `isSupportLinearMotorVibrate` needs `sys.haptic.motor` = `linear` (or `zlinear`) and the new
   feedback needs `sys.haptic.version` = `2.0`.
2. **Dynamic effects.** `android.os.DynamicEffect` (a `CombinedVibration`, played by `android.os.HapticPlayer` /
   `miui.os.HapticPlayer`) is an HE pattern (AAC RichTap format: `Metadata`/`Version`, `Pattern` or
   `PatternList` of `transient`/`continuous` events with `Intensity`, `Frequency` 0–100, `Curve` points; up to 16
   events, 50 s), encapsulated into an `int[]`. HyperOS uses them when `sys.haptic.dynamiceffect.richtap=true`.
3. **Service.** `com.android.server.vibrator.VibratorManagerServiceImpl` applies the Xiaomi policies (weaker or
   no vibration while the camera records: `sys.haptic.WeakenVibrationWhenRecording`, `ignoreWhenCamera`,
   `reduceAmplitude*`; BCL low battery `sys.haptic.BCLMode` and `ro.vendor.audio.haptic.BCLAmplitudeL0–2`; WeType
   keyboard strength; low power) and talks to the HAL: the AOSP `android.hardware.vibrator.IVibrator`
   (`IVibrator/default` when the vendor API level is 202504 or later, `IVibrator/vibratorfeature` before) for
   `perform`, `compose`, `on`, `setAmplitude`, and, only with a linear motor, its Binder extension
   (`getExtension()`) `vendor.hardware.vibratorfeature.IVibratorExt` (Java stub in the same jar):

   | Code | Method | Used for |
   |---|---|---|
   | 1 | `play(int[] he, int loop, long interval, int amplitude)` | dynamic effects (`playDynamicEffectIfItIs`) |
   | 2, 3, 4 | `pause()`, `stop()`, `seekTo(long)` | dynamic effect playback |
   | 5 | `setAmplitudeExt(float, int)` | weaker vibration while recording, tagged vibrations, init |
   | 6 | `configStrengthForEffect(int effect, float strength)` | tagged vibrations, WeType typing strength |
   | 7 | `setUsageExt(int usage)` | the usage of each vibration (`vibrationThreadSetParameters`) |

4. **nezha HAL.** `odm/bin/hw/vendor.xiaomi.hardware.vibratorfeature.service` serves `IVibrator` V2 and the
   extension, over several chips (`init` lines for Qualcomm PMIC haptics, Awinic AW86224, SI 6887;
   `odm/lib64/vendor.hardware.vibratorCL.impl.so`; `libaachaptics.so` for RichTap HE): on nezha the Qualcomm
   effects are PCM streams through PAL (`libstream_haptics.so`, `Hapticsconfig.xml`, `/odm/firmware/effectN.bin`),
   and `persist.vendor.audio.vibrator.aihaptic` is audio-coupled haptics through the audio HAL.

On the S20+ the HyOS990 HAL answers the AOSP calls (effects 0–5, 21, HyperOS ids 6–9 and 11, the 8 primitives,
continuous with amplitude) and has no extension: `getExtension()` gives null, so a dynamic effect reaching the
service is dropped (`skip play dynamicEffect`) and the strength, amplitude and usage hints are not applied.
`product/HyperOS haptics` sets the same `sys.haptic.*` values as nezha except `dynamiceffect.richtap`,
`BCLMode`, `onetrack`, `runin` and the demo delays. The next section adds it.

## IVibratorExt in the HyOS990 HAL (25/12/2026)

The HAL serves the Xiaomi extension since 25/12/2026 (not built into an image yet):

- `aidl/vendor/hardware/vibratorfeature/IVibratorExt.aidl`, written from the HyperOS client stub (method order =
  transaction codes 1–7, all two-way), NDK code generated by `scripts/vibrator_build.sh` with the stub's version 1
  and hash `c89ccddc…`, VINTF stability (system_server may call it).
- `service.cpp` attaches it to the IVibrator binder (`AIBinder_setExtension`) and registers that binder as
  `IVibrator/default` and `IVibrator/vibratorfeature`: with `ro.vendor.api_level` 29 the HyperOS service asks for
  `vibratorfeature` (before, the lookup was denied by SELinux, the instance did not exist and `mHalExt` stayed null).
  `vendor/LineageOS vibrator/` labels it `hal_vibrator_service` in `vendor_service_contexts`; the VINTF fragment
  declares both instances (the HyperOS framework matrix lists `default` and `vibratorfeature`). A failed
  `vibratorfeature` registration is only logged.
- `HePattern.cpp` reads both `DynamicEffect.encapsulate()` layouts (HE patterns and primitives, see the header);
  `VibratorExt.cpp` plays them on a thread: transient events as the CLICK, HEAVY_CLICK or THUD wave of
  `hyos_haptics.conf` (sharpness ≥ 67, ≥ 34, below), continuous events as continuous vibration whose intensity
  follows the event and global curves every 25 ms (a click over a continuous event cuts it and the rest resumes
  after the click); frequency is not controllable on the CS40L25. `loop` (1–100) and `interval` (ms) repeat it;
  `amplitude` 1–255 scales it (-1: as is). `pause`/`stop` stop it, `seekTo` restarts a playing effect there. A
  framework vibration (`on`, `perform`, `compose`, `off`) stops a playing dynamic effect; HyperOS calls `off` only
  to cancel one (`cancelDynamicEffectIfItIs`) and ignores other vibrations while one plays.
- `setAmplitudeExt(amplitude, reason)` scales every vibration until that reason is cleared with a negative value
  (above 1 is read as 0–255); `configStrengthForEffect(effect, strength)` scales one effect id (the WeType keyboard
  sends effect 7); `setUsageExt` is logged only.
- `product/HyperOS haptics` sets `sys.haptic.dynamiceffect.richtap=true`, as nezha.

Checks: `tests/test_vibrator_he.sh` (host build of `HePattern.cpp`: both layouts, curve interpolation, global
intensity, broken arrays refused); the HAL and `test/hyos_vibrator_ext_probe` built with the symbol audit; on the
S20+ (25/12/2026) the new HAL ran live from `/data/local/tmp` in place of `vendor.vibrator-default` and the probe,
through `getExtension()` of `IVibrator/default`, played three clicks (driver waves 58, 23, 77), a one-second
ramp, a continuous event with two clicks, the clicks three times 300 ms apart, and a strong CLICK at 10000 then
3000 with `setAmplitudeExt(0.3, 4)`; the original HAL was started again. The owner, holding the phone on a second
run, found all five "perfect". Not tested yet: HyperOS itself calling
the extension (needs the VINTF declaration and the service context of a build).
