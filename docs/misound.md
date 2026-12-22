# MiSound with our own effects

Owner's request (22/12/2026): drive the HyperOS MiSound sound effects screens with an effect written by HyOS990 instead of
Xiaomi's engines (the Qualcomm DSP path of nezha, the AArch64-only `libmis6` CPU engine of mist; see
[misound-exynos9611.md](misound-exynos9611.md)), on both phones and tuned as we like. Phase 1 (this document so far):
how the MiSound app reaches its effect. Phase 2: our effect with an equalizer and a limiter.

## Phase 1: the protocol (read from nezha OS4.0.5.0, 22/12/2026)

Sources: `product/app/MiSound/MiSound.apk` (nezha SHA-256 `fcf42038…`, mist `1efeb0d6…`), `system_ext/framework/miui-framework.jar`
and `miui-services.jar` of nezha, decompiled with apktool into `out/analysis/misound/` (not in the repository).

### Two channels

1. **The effect object** `android.media.audiofx.MiSound` (miui-framework.jar), an `AudioEffect` opened with the null type and
   the implementation UUID `5b8e36a5-144a-4c38-b1d7-0002a5d5c51b` (the `misoundfx` entry of the donors' `audio_effects`
   files). In HyperOS 4 it is driven by the framework, not by the app:
   - `BaseEffectPresenter` (behind `AudioEffectCenter`): `setEnabled`, `getEnabled`, `set3dSurround`, `setNoSpatialFlag`,
     `setSuperEffectProfile`, `hasControl`, `release`;
   - `MiSoundEffectController` (miui-services.jar): `setVolumeIndex`.
   - The app itself only creates it by reflection and calls `setEnabled`.
2. **Audio HAL parameters** (`AudioManager.setParameters`), sent by the app's Dirac helpers (`DiracUtils`, `WtDiracUtils`):
   - `diracband=<band>;value=<float>`: the 7-band equalizer of `DiracEqualizer` (bands 0..6);
   - `dirac=<state>`, `dirac_enabled=<bool>`, and the headset type through `dirac` as well;
   - unrelated keys of other screens: `hifi_mode`, `hifi_volume`, `old_volume_curve`, `dolby_mode`, `status_speaker_clean`,
     `sound_transmit_*` (hearing assist), `vpnr_*` (voiceprint), `set_spk_ring_filter_mask`.

   So the equalizer reaches the audio HAL, not the effect: on Qualcomm the HAL hands it to the DSP.

### Effect parameters (`MiSound` class constants)

`setParameter(int id, int value)` unless noted; getters use the same ids.

| Id | Name | Value |
|---|---|---|
| 1 | HEADSET_TYPE | int (`MISOUND_HEADSET_*`: 0 none, 1 MEP100 … 0x1b EM037, 5 general, 6 general in-ear) |
| 2 | EQ_LEVEL | param `[2, band]`, float |
| 3 | MODE | int (0 music, 1 movie) |
| 4 / 5 / 7 | MUSIC / MOVIE / MOVIE_MODE | int (movie: 0 cinema, 1 studio) |
| 8 | HIFI_MODE | int |
| 9 | EQ_COMPENSATION_ENABLE | int (ears compensation on/off) |
| 10 / 11 | EQ_COMPENSATION_LEFT / RIGHT | param `[id, band]`, float, 6 bands |
| 12 / 13 | …_LEFT_SAVE / RIGHT_SAVE | same |
| 14 | EQ_COMPENSATION_EXAMPLE | int |
| 15 | SCENARIO | int (0 default, 1 music, 2 movie, 3 vocal, 4 auto) |
| 16 / 17 / 18 | MOVIE_SURROUND / MOVIE_VOCAL / MOVIE_MODE_ENABLE | int |
| 19 | HEADSETLIST | get only, 300 bytes of ints |
| 20 | 3DSURROUND | int |
| 23 | SOUNDID_GAIN | param `[23, i]`, float |
| 24 | SOUNDID_ENABLE | int |
| 25 | ENABLE | int |
| 26 / 27 | EARSCAN_ENABLE / EARSCAN_VALUES | int / the whole float array as bytes |
| 29 | NO_SPATIAL_FLAG | int |
| 30 | VOLUME_INDEX | int |
| 31 | SUPER_EFFECT_PROFILE | int |

### Which platform logic runs

`AudioEffectCenter` picks a presenter: ADSP spatial (`ro.vendor.audio.adsp.spatial`), Qualcomm (`Build.HARDWARE` matches
`qcom`), MediaTek (`Mediatek`), Franklin (`ro.audio.effect.center.support.xring`, Xiaomi's own SoC) or Spreadtrum
(`ro.hardware` `arctic`/`somalia`). On the S20+ (`exynos990`) and the M21s (`exynos9611`) none matches: it logs
"Unsupported Device" and has no presenter, so the framework part of channel 1 does nothing. The Franklin presenter (no
Qualcomm DSP behind it) is the candidate, through `ro.audio.effect.center.support.xring=true`; to test on a device.

### State in HyOS990 before this work

`vendor/HyperOS Dolby control` (`src/dap_hyos.c`, both platforms) answers the `5b8e36a5-…` implementation UUID with a
neutral effect so that MiSound can open (needed with the donor `ro.vendor.audio.soundfx.type=mi`), next to the Dolby DAX3
wrapper.

## Phase 2 plan: our effect, equalizer and limiter

- A library of our own with the legacy effect interface (`effect_interface.h`), ARM32 and ARM64 (the HAL of each phone),
  that takes over the `5b8e36a5-…` UUID from the neutral effect of the Dolby module. It keeps every parameter of the table
  above (GET returns what SET stored), and processes float stereo at the stream rate.
- DSP v1: the 7-band graphic equalizer (peaking biquads, formulas of Robert Bristow-Johnson's "Audio EQ Cookbook") and an
  output limiter (no clipping with boosted bands).
- The equalizer values arrive as `diracband` HAL parameters (channel 2): the audio HAL has to hand them to the effect library
  loaded in the same process. On the S20+ the HIDL audio HAL implementation is built from source here
  (`scripts/audio_build.sh`); on the M21s it is to check.
- To read on a device first: which MiSound screens the app shows on Exynos (`support_dirac`, `ro.vendor.audio.soundfx.type`),
  the "Unsupported Device" log, and the band frequencies and gain range of the equalizer (`EqualizerView`).
