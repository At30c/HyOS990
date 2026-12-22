# MiSound with our own effects

Owner's request (22/12/2026): drive the HyperOS MiSound sound effects screens with an effect written by HyOS990 instead of
Xiaomi's engines (the Qualcomm DSP path of nezha, the AArch64-only `libmis6` CPU engine of mist; see
[misound-exynos9611.md](misound-exynos9611.md)), on both phones and tuned as we like. Phase 1:
how the MiSound app reaches its effect. Phase 2 (below): our effect with an equalizer and a limiter.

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
   - The app itself creates it by reflection (`MiSoundWrapper`, session 0) and calls `setEnabled`, and with
     `ro.vendor.audio.soundfx.type=mi` also sends the equalizer to it (correction below).
2. **Audio HAL parameters** (`AudioManager.setParameters`), sent by the app's Dirac helpers (`DiracUtils`, `WtDiracUtils`):
   - `diracband=<band>;value=<float>`: the 7-band equalizer of `DiracEqualizer` (bands 0..6);
   - `dirac=<state>`, `dirac_enabled=<bool>`, and the headset type through `dirac` as well;
   - unrelated keys of other screens: `hifi_mode`, `hifi_volume`, `old_volume_curve`, `dolby_mode`, `status_speaker_clean`,
     `sound_transmit_*` (hearing assist), `vpnr_*` (voiceprint), `set_spk_ring_filter_mask`.

   **Correction (22/12/2026, phase 2):** that holds for the Dirac helpers only. With `ro.vendor.audio.soundfx.type=mi` (set by
   `vendor/HyperOS Dolby control`) the app picks `MiSoundUtils` (`d0/d`), whose `setLevel` only writes the `diracband=…` text to
   the log and calls `MiSound.setLevel(band, float)` on the effect. So on HyOS990 the equalizer reaches the effect, and the audio
   HAL needs no hook.

### Effect parameters (`MiSound` class constants)

`setParameter(int id, int value)` unless noted; getters use the same ids.

| Id | Name | Value |
|---|---|---|
| 1 | HEADSET_TYPE | int (`MISOUND_HEADSET_*`: 0 none, 1 MEP100 … 0x1b EM037, 5 general, 6 general in-ear) |
| 2 | EQ_LEVEL | param `[2, band]`, float as text (see below) |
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

### Float values travel as text

`setLevel`, the ears compensation setters (10 to 13) and `setSoundIdGain` (23) send `String.valueOf(float).getBytes()`: the
value of `effect_param_t` is ASCII text of variable length, without a terminator. `getLevel` reads 10 bytes and builds a `Float`
from them (Java trims the trailing NULs; an empty answer throws `NumberFormatException` in the app). `setEarScanValues` (27)
sends the raw little-endian floats. `getEnabled` reads parameter 25, which `setEnabled` writes before `AudioEffect.setEnabled`.

### The equalizer screen

`GeqView` (`layout_dolby_geq`, the sound effects equalizer) has 10 bands from -6 to +6 (dB; labels -100%..100%) and no frequency
labels. On every change it calls `setLevel` on the MiSound helper and, when Dolby is supported, also writes the 20-band Dolby
equalizer (value × 16, the odd Dolby bands interpolated). The presets are `dax_geq_preset_values` (10 values each). So the
Dolby wrapper and the MiSound effect both receive the curve; the effect selector (Dolby, MiSound, none) turns one of them on.

### Who holds the effect

`BaseEffectPresenter.getMiSoundInstanceSafely()` creates `new MiSound(0, 0)` (session 0, the output mix) and keeps it;
`mIsMisoundSupported` is always true in the base class. On Exynos no presenter is picked (see above), so the effect lives only
while the app keeps its own `MiSoundWrapper`. The nezha vendor sets `persist.vendor.audio.misound.disable=true` (Dolby device),
which the LineageOS vendor of HyOS990 does not carry. The MiSound app is not persistent (no `android:persistent`), and its `support_dirac` resource (read by `EffectUtils.isSupportMiSound`) is true.

## Phase 2: our effect (22/12/2026)

`port/vendor/MiSound effect` (priority 41, after `vendor/HyperOS Dolby control`, Exynos 990 and 9611): `libmisoundfx_hyos.so`
for ARM32 and ARM64 (`compile.sh`, NDK of the audio group, only `AELI` exported, only libc/libm/liblog/libdl needed). `apply.sh`
adds the library to `audio_effects.xml` and points the `misoundfx` entry (declared by the Dolby module for its neutral effect) to
it.

- `src/misound_hyos.c`, the effect: legacy effect API 2.0 (library 3.0), descriptor insert/last with device indication. Every
  parameter is stored (64-bit keys `[id, index]`, values up to 128 bytes) and GET answers what SET stored; text floats are parsed
  and answered as text that fits the read size (`"0.0000"` when unset). The store is shared by the instances (AudioFlinger
  recreates the HAL instance on output changes) and saved, except "enabled", in `/data/vendor/hyos_dolby/misound` (directory, rc
  and SELinux type of the Dolby module; magic `HMIS`, version 1). Float and 16-bit streams, 1 to 8 channels. Enable fades in over
  10 ms; disable fades out over 10 ms and then answers `-ENODATA`, so AudioFlinger stops calling it.
- `src/misound_dsp.c`, the processing: 10 peaking biquads (31.25, 62.5, 125, 250, 500 Hz, 1, 2, 4, 8, 16 kHz, Q = √2, RBJ
  "Audio EQ Cookbook", double precision), gains clamped to ±12 dB and moved at 48 dB/s; a pre-gain of half the highest boost of
  the whole curve (64-point log grid); a look-ahead peak limiter linked across channels (1 ms sliding minimum plus 1 ms moving
  average, 80 ms release, ceiling -0.5 dBFS).
- `tests/test_misound_effect.sh` (host build plus `tests/misound_effect_host.c`, then the ARM builds): band 1 kHz at +6 dB gives
  +3.03 dB at 1 kHz and -2.92 dB at 125 Hz (pre-gain -3 dB); flat is unity; every band at +6 dB with a full-scale sine peaks at
  0.9440; the fade out ends in 480 frames with no step above 0.006; the 16-bit path matches; the saved state comes back in a new
  process; foreign UUIDs, 12-byte parameters, non-numeric text and unsupported configurations are refused.
- `scripts/misound_test_kit.sh install|status|remove`: device test without an image. It builds the library, rewrites the
  phone's `audio_effects.xml` like `apply.sh`, bind-mounts (root, init's mount namespace) a copy of the soundfx directories with the
  library and the rewritten file over `/vendor`, and restarts the audio HAL; a reboot or `remove` undoes it.
  `presenter-on` sets `ro.audio.effect.center.support.xring=true` live with resetprop and restarts zygote, so system_server's
  `AudioEffectCenter` (used by `AudioServiceStubImpl`, `DolbyEffectController`, `MiSoundEffectController`) gets the Franklin
  presenter and holds the effect after the app closes; `presenter-off` deletes the prop.

## Phase 3: the other MiSound controls (22/12/2026)

Read from the app and the framework (nezha), then turned into processing in the same library:

| Control (who sends it) | Parameter | What our effect does |
|---|---|---|
| Scenario, "misound_effect_setting" (app; values 4 auto, 1 music, 2 video, 3 vocal; 6, 60 and 61 for speaker modes) | 15 | Our tone curves on the 10 bands: music a gentle V, video a little bass and presence plus widening (0.35) and a voice lift (+2 dB), vocal less bass and more 1–4 kHz, auto a lighter music curve; other values flat |
| Speaker "super effect" (MiAudioService → MiSoundEffectController → AudioEffectCenter → `setSuperEffectProfile`: bass 1, voice 2) | 31 | 1: bass boost (+5 dB at 31–62 Hz, +3 at 125 Hz); 2: clear voice curve plus a +2 dB voice lift |
| Virtual surround switch (app `effect_3d_surround_switch` → `set3dSurround`) | 20 | Stereo widener: the side signal above 200 Hz × 1.7 (+4.6 dB), the bass stays mono; off while the no-spatial flag (29) is set |
| Customized sound, the hearing test (app `CustomizedSoundFragment`; tones of 250 Hz to 8 kHz in `assets/`; `setEarsCompensationAllEQLeft/Right`: bands 1..5 with the `_SAVE` id, band 6 with the plain id; age presets from "-42,-42,-42,-42,-39,-36") | 9, 10–13 | Per-ear peaking gains on our 250 Hz..8 kHz bands: half of the threshold above -42 (half-gain rule, 12 dB at most), the newer of the two ids per band; per ear on headphones, the mean of both ears on the earpiece and speaker (`EFFECT_CMD_SET_DEVICE`) and on non-stereo streams |
| SoundID (app `SoundIdUtil`: `setSoundIdEnable`, `setSoundIdGain` with 9 gains) | 24, 23 | The 9 gains added on our bands from 62.5 Hz (assumption: the app does not name their frequencies) |
| Ear canal scan (`EarCanalCompleteActivity` → `setEarScanValues`, 1024 raw floats, 4096 bytes) | 27 | Kept and saved, not processed (it needs Xiaomi earphones) |
| Volume index (system_server `MiSoundEffectController`, only with `mi_multilevel_volume`), headset type | 30, 1 | Kept |

The movie levels (16–18) are not sent by this app version. The DSP grew a curve per side, a mid/side stage (widener with a 200 Hz
Butterworth crossover on the side, 2.5 kHz peaking voice lift on the mid, widening moved at 2/s) and a pre-gain that includes the
voice lift. The parameter store keeps a write order (for the two compensation ids) and a separate 4 KB value; the state file is
version 2 (version 1 files are ignored). The processing threads read the derived settings from two buffers published with a
version counter. `tests/test_misound_effect.sh` gained a check per control (vocal tilt 5.8 dB between 2 kHz and 62.5 Hz, bass
profile 6.5 dB, SoundID band 5.95 dB, ears compensation 6.0 dB left over right on headphones and 0 on the speaker, newer id wins,
surround +4.74 dB on a side signal and nothing on a centred one or with the no-spatial flag, video widening 2.3 dB, ear scan
read back and restored).
Not tested on a device yet. To check there: the effect selector offers MiSound; `dumpsys media.audio_flinger` shows
"HyOS990 MiSound" on session 0 and the log (`HyosMiSound`) shows the band values when the equalizer moves; the effect keeps
running after the app is closed (if not: the Franklin presenter through `ro.audio.effect.center.support.xring=true`, or a holder
of our own); the sound on the speaker and on headphones, and the band frequencies against how the curve looks; the scenario, surround, customized sound and SoundID screens (phase 3) and whether the hearing test values fit the -42 reference.
## Device test on the S20+ and the app's feature switches (22/12/2026)

Kit test on the S20+ LTE (0.3.3, `scripts/misound_test_kit.sh install`, run through the Windows adb):

- The effect loads on session 0 ("HyOS990 MiSound", active; the Dolby DAX3 effect stays disabled while MiSound is
  selected), the app enables it, the equalizer reaches it (parameter 2, ten bands, presets and drags) and the owner
  heard the changes on the speaker.
- Without headphones the app shows only the equalizer and the headset controls: that is the app's design
  (`HeadsetSettings.refreshEnabled`).
- With Bluetooth headphones it still hid the rest: the MiSound app gates every control on vendor properties (`z/m` and
  `d0/c` of the app), which the HyperOS donors set and the LineageOS vendor does not:

  | Property | Control | Donors |
  |---|---|---|
  | `ro.vendor.audio.misound.bluetooth.enable` | effects on Bluetooth headphones (`z/m.A()`) | nezha, mist, rodin: true |
  | `ro.vendor.audio.sfx.earadj` | customized sound, the hearing test (`d0/c.l()`) | all: true |
  | `ro.vendor.audio.support.sound.id` | SoundID; when true the app removes the hearing test (they exclude each other) | nezha, rodin: true |
  | `ro.vendor.audio.feature.spatial` | bit 1: virtual surround (`z/m.x()`, `EffectUtils.isSupportSurround`) | nezha, rodin: 5 (bits 0 and 2, their spatial audio, no surround) |
  | `ro.vendor.audio.sfx.scenario` | scenario selector, removed anyway while `ro.vendor.audio.dolby.dax.support` is true (as on nezha) | all: true |
  | `ro.vendor.audio.soundfx.usb` | USB-C headphones count as headphones (`d0/c.n()`) | all: true |

  Even set, they were `vendor_default_prop`, which the app cannot read: it runs in `platform_app_36` (the Android 17
  domain of platform apps targeting SDK 36), "Access denied finding property".
- The virtual surround switch is drawn from `persist.vendor.audio.3dsurround.enable` (HeadsetSettings reads it after its
  own `ACTION_3D_SURROUND_STATE_CHANGED` broadcast) and parameter 20 is never read back; Xiaomi's vendor effect writes
  the property when the parameter changes (`libmisoundfx_aosp_aidl_ext.so` on nezha, `vendor_audio_prop`). Ours did not,
  so the switch went back to off on every tap (the app only ever sent 1).
- Live check, with the properties set by `resetprop`, SELinux permissive during the test (the owner agreed; enforcing
  restored after) and the app restarted: SoundID ("Efeitos personalizados") and the virtual surround ("Som imersivo
  virtual") appeared and worked on Bluetooth headphones (so the session-0 effect follows the music to the Bluetooth
  output); with the effect writing the property, the switch turns on and off. Owner: the surround "funciona bem demais".

Fix in the module:

- `props.txt`: the Bluetooth, hearing test, SoundID, surround (`feature.spatial=2`) and USB properties. The scenario
  property is left out: the app hides the selector while Dolby is offered.
- `property_contexts.txt`, appended by `apply.sh`: `build_vendor_prop` (readable by every domain) for the fixed ones;
  for the switch our public vendor property type `hyos_misound_prop`, set by `hal_audio_default` and read by
  `platform_app`, `platform_app_36`, `priv_app`, `priv_app_36`, `system_app` and `system_server` (versioned attributes,
  as `vendor/Display feature properties on LineageOS` and `vendor/Xiaomi MIVI camera` do).
- `src/misound_hyos.c`: writes the switch property on parameter 20 and when the first instance is created (the saved
  value), only when it changes.
- Checks: `tests/test_misound_effect.sh` (new: the switch published as true and false), `apply.sh` on a copy of the
  y2slte port vendor (applied, refused a second time) and the whole policy (the port's system, system_ext and product
  CIL with the new vendor and odm) compiled with secilc as init does (this phone does not use the vendor
  `precompiled_sepolicy`).
- `scripts/misound_test_kit.sh remove`: lazy unmount; the running HAL kept `/vendor/lib64/soundfx` busy and the next
  install deleted the directory still mounted there.

Pending: the image test (OTA), and the hearing test screen, which the app offers only with
`ro.vendor.audio.support.sound.id` unset.
