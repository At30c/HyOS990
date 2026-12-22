# MiSound of the mist donor on the Exynos 9611 (investigation, 21/12/2026)

Galaxy M21s/F41 with the LineageOS f41 vendor. Nothing is built yet; this records what the mist (Redmi Note 17,
OS4.0.7.0.XPUCNXM, Snapdragon "parrot/ravelin" audio SKUs) sound effects are made of and what can move.

## What the mist offers

- Props: `ro.vendor.audio.soundfx.type=mi`, `sfx.earadj`, `sfx.scenario`, `misound.bluetooth.enable`, `soundfx.usb`,
  `feature.customizedsound`, `fweffect`, `karaoke.enable`, `voice.change.support`, `clean_speaker`;
  `support_dolby=false`, no surround, mono speaker (`spk.stereo=false`), no Hi-Fi.
- Effects (`vendor/etc/audio/sku_ravelin/audio_effects*.xml`): `misoundfx` (uuid 5b8e36a5-144a-4c38-b1d7-0002a5d5c51b),
  the AOSP bundle/reverb/loudness/dynamics/downmix, Qualcomm volume listeners, `spatializer` (software), `haptic_generator`.

## How MiSound is built on the mist

- `vendor/lib64/soundfx/libmisoundfx_aidl.so` (AIDL effect, `aidl::qti::effects::EffectMiSound`): the bridge. It needs
  `libar-pal` (Qualcomm PAL) and the AIDL effect HAL; a `MiSound_setEnabled_QcomDsp` path hands work to the Hexagon DSP
  (`vendor/lib/rfsa/adsp/misound_res_*.bin`, also the karaoke resources).
- `vendor/lib64/libmis6.so` (310 KB, AArch64 only, needs only liblog/libm/libdl/libc): the CPU engine (parametric and
  graphic EQ, multiband DRC, limiter, bass enhancement, reverb, crosstalk cancellation, voice enhancer), with built-in
  tuning (no file). The bridge uses five calls: `new_mis(config)` (sample rate, channel count, a 512 KB work buffer the
  bridge mallocs), `mis_set_single_param(h, -1, id, 1, float)`, `mis_set_param(h, -1, id, float *, n, 1)`,
  `mis_process_given_interleaved_float`, `remove_mis`.
- `EffectMiSoundContext::setParams` takes the legacy `effect_param_t` bytes (parameter id at byte 12, value from byte
  16) and switches on `t_misound_params` (NONE 0, HEADSET_TYPE 1, EQ_LEVEL 2, MODE 3, ... SCENARIO 15, 3DSURROUND 20,
  EFFECT_ENABLE 21, BYPASS_NEXT_OFF 22, SOUNDID_GAIN 23, SOUNDID_ENABLE 24, ENABLE 25, EARCANALSCAN_ENABLE 26,
  EARCANALSCAN_VALUE 27, END 28). On the CPU engine only these are handled; the rest log "unsupport parameters!":
  - ENABLE -> engine id 0x100000;
  - EQ_LEVEL (band EQ), EQ compensation enable/example -> 0x250000 / 0x260000 (and per-ear left/right arrays of 6,
    0x250000..0x270000 at creation; `persist.vendor.audio.ears.compensation.*`);
  - SOUNDID_ENABLE -> 0x230000 (array of 6 at 0x240000), SOUNDID_GAIN -> 0x270000 (`persist.vendor.audio.sound.id.state`,
    `soundid.gain`);
  - EARCANALSCAN_ENABLE -> 0x290000, EARCANALSCAN_VALUE -> 0x2a0000 (array of 1024;
    `persist.vendor.audio.earcanalscan.*`);
  - a 10-band "HD EQ" array at 0x220000 at creation (`persist.vendor.audio.sfx.hd.eq`).
  Headset type, modes, music/movie, surround and Hi-Fi are not processed by the CPU engine on the mist.

## Why it does not load as is on the M21s

- The kernel and drivers (ABOX, ALSA, card `Exynos9610-Audio`) are 64-bit, but the user space audio HAL is Samsung's
  closed ARM32 `audio.primary.exynos9611.so` (libaudioproxy, DiamondVoice, PostProcessConvertor, secril for calls), so
  `android.hardware.audio.service` and the HIDL effects it hosts are 32-bit. libmis6 exists only as AArch64 in every
  extraction we have (mist, nezha, rodin).
- Karaoke in-ear monitoring and the voice changer are Qualcomm HAL parameters; the DSP resources do not exist on Exynos.

## Plan (owner's choice, item 2)

A 32-bit legacy effect (`misoundfx` uuid) inside the HIDL HAL that copies each buffer to a small 64-bit service running
libmis6 through shared memory, and our own translation of the handled `t_misound_params` (above) to the engine ids.
Expected result: personalized hearing (ear canal scan, per-ear compensation), Sound ID and the HD EQ; not the DSP-only
features. Already on the M21s without work: the AOSP spatializer and haptic generator; the Samsung Dolby DAP
(`libswdap`, 32-bit) can reuse the S20+ wrapper.

## MiSound settings closed on the M21s (21/12/2026)

Opening Settings > Sound effects closed MiSound (`NullPointerException` on `String.equals` in the headset settings
fragment, `h.i.Q0`). The fragment builds its effect list from two checks: Dolby, when
`ro.vendor.audio.dolby.dax.support` is true, and MiSound, when the `support_dirac` resource is true (Dirac). The installed
vendor (images of 20/12) did not have the Dolby props yet and the M21s has no Dirac, so the list was empty and the selected
value null. `vendor/HyperOS Dolby control` sets the props (relabelled `build_vendor_prop`, readable by the app) from the next
image on; the label is read by init at boot, so it could not be tested by changing the props live.
