# HyOS990 vibrator HAL (Cirrus CS40L25, cs40l2x)

Source: `modules/exynos990/vibrator/`, built by `scripts/vibrator_build.sh` (group `vibrator`),
installed by the `vibrator/` part of `platforms/exynos990/port/vendor/LineageOS`; HyperOS haptic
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
