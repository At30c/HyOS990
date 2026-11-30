# HyperOS Dolby Atmos on the Exynos 990

Analysis of the extraction `nezha/OS4.0.5.0.XPACNXM`, the y2slte port and the earlier
capture from the device. The DT_NEEDED list and the hashes of the inspected binaries are in
`out/diagnostics/atmos-y2s.q68kYA/dolby-elf.txt`.

## How the donor loads Dolby

1. `vendor/etc/init/audiohalservice_qti.rc` starts `vendor.audio-hal-aidl`, running
   `vendor/bin/hw/audiohalservice.qti`. The manifest `audioeffectservice_qti.xml` announces
   `android.hardware.audio.effect.IFactory/default` AIDL v3.
2. The executable contains `ro.boot.product.vendor.sku` and the paths `/odm/etc/audio/sku_`
   and `/vendor/etc/audio/sku_`. The loader `vendor/lib64/hw/libaudioeffecthal.qti.so`
   contains the parser for `audio_effects_config.xml` and the alternative
   `audio_effects_config_stub.xml`. The main XMLs of canoe, alor and whale agree on the Dolby
   entries. The effective priority of the XMLs and the SKU of a running nezha have not been
   observed yet.
3. The factory resolves the library by the implementation UUID, opens the ELF with `dlopen`
   and looks up `queryEffect` and `createEffect` with `dlsym`. These symbols are in the four
   Dolby plugins inspected.
4. In parallel, `dms-service.rc` starts `vendor.dolby.dms.service` as `media`, in the groups
   `audio media`, and creates `/data/vendor/dolby` with mode 0770. The manifest announces
   `vendor.dolby.dms.IDms/default`. `libdmshal.so` looks up the Binder service and implements
   client registration and callbacks. `libdlbdsservice.so` manages state, profiles,
   equalization and per-output settings. The binary contains the paths
   `/odm/etc/dolby/dax-default.xml`, `/vendor/etc/dolby/dax-default.xml` and
   `/data/vendor/dolby/dax-extra.xml`. The Spatializer storage has its own
   `dax-default-spatializer.xml` paths.

| Mode | ARM64 plugin | Implementation UUID | Evidence |
| --- | --- | --- | --- |
| Main Atmos | `libhwdapaidl.so` | `9d4921da-8225-4f29-aefa-39537a04bcaa` | DapHwEffect, DMS client and Qualcomm GEF integration |
| Games | `libswgamedapaidl.so` | `3783c334-d3a0-4d13-874f-0032e5fb80e2` | Local PCM processing and DMS client |
| Dolby Spatializer | `libswspatializeraidl.so` | `ccd4cf09-a79d-46c2-9aae-06a1698d6c8f` | Local PCM processing, own storage and DMS client |
| Volume listener | `libdlbvolaidl.so` | Music `40f66c8b-5aa5-4345-8919-53ec431aaa98` | The XML applies `dlb_music_listener` to music. It also declares ring and alarm |

The Xiaomi `mispatializer` (`bb8c97a8-cc6c-11ec-9d64-0242ac120002`) is another
implementation. The `libspatializer_aosp_aidl_*.so` variants inspected have a direct
dependency on `libar-pal.so`.

## Why the main Atmos depends on Qualcomm

`libhwdapaidl.so` calls `dlopen` at `0x5e680` and contains `libqtigefar.so` and the entries
`gef_register_session`, `gef_enable_effect`, `gef_set_ar_param`, `gef_get_ar_param` and
`gef_store_ar_cacheparam`. `libqtigefar.so` requires `libar-pal.so`,
`libaudioplatformconverter.qti.so` and the Audio Core AIDL v3 ABI. `libar-pal.so` in turn
requires `libar-gsl.so` and `libagmclient.so`. The chain ties the effect to the Qualcomm
audio stack, besides the Dolby service. The inspection found neither `dap_cpdp_process` nor a
PCM processing routine specific to `DapHwEffectImpl`.

The games and Dolby Spatializer plugins, on the other hand, export `dap_cpdp_process`,
implement `effectProcessImpl(float*, float*, int)` and call `dap_cpdp_process` from the
library itself. The calls are at `0x298eb8/0x299318` in the games plugin and
`0x2a8770/0x2a8bd0` in the Dolby Spatializer. Both connect to the DMS. They do not declare
PAL in DT_NEEDED. The presence of Dolby initialization and license validation routines
requires proving that the original configuration can initialize on the Exynos.

## What to use to validate on the Exynos

The first candidate to prove **donor processing** is `libswgamedapaidl.so`, with its
original UUID, a test client and stereo PCM. The Dolby Spatializer is a second candidate if
the spatial mode is to be investigated. The proof can start in an isolated ARM64 process
using `queryEffect` and `createEffect` directly, with opening of the effect, FMQ queues and
comparison of PCM before and after processing. This separates loading, initialization,
control and processing errors from integration errors with AudioFlinger and MiSound.

Initial donor set for the games test:

- Plugin `vendor/lib64/soundfx/libswgamedapaidl.so` and Dolby libraries
  `libdapparamstorage.so`, `libdlbpreg.so`, `libdmshal.so` and `vendor.dolby.dms-V1-ndk.so`.
- To test the full control, `vendor.dolby.dms.service`, `libdlbdsservice.so`,
  `dms-service.rc`, `dms-service.xml` and `dax-default.xml`. The Xiaomi configuration is the
  initial reference to validate the engine. Speaker profiles and gain curves need to be
  evaluated for the Samsung transducers.
- ARM64 AIDL dependencies: `android.hardware.audio.effect-V3-ndk.so`,
  `android.media.audio.common.types-V4-ndk.so`, `android.hardware.common-V2-ndk.so`,
  `android.hardware.common.fmq-V1-ndk.so`, `libaudioaidlcommon.so`,
  `libaudio_aidl_conversion_common_ndk.so`, `libbinder_ndk.so` and `libfmq.so`. Close the
  remaining dependencies with the ELF inventory and check symbols, versions and visibility in
  the effective namespace.
- The DMS also depends on `libxml2.so`, `libcrypto.so`, `libsqlite.so`, `libxlog.so` and
  `libmisight.so`, among others. The donor's Vendor files for `libmisight`, `libxlog`,
  `libaudioaidlcommon` and the AIDL conversion library have hashes different from their
  namesakes in System/System Ext. The Samsung `libspatializerparamstorage.so` also differs
  from the donor's. For the second option, include the donor's Dolby version with
  `dax-default-spatializer.xml`, checking the ABI without overwriting the Samsung one.
- In the final integration, create a context and permissions for the DMS instance and its
  data directory, limited to the processes that actually access the service. The donor labels
  the instance as `hal_aidl_dms_service` and the executable as `hal_aidl_dms_default_exec`.
  The isolated test process does not need to publish the Qualcomm global effects factory.

The extracted port layout does not have the effect AIDL v3 and audio common types v4
libraries as standalone files. The audit of the runtime namespace still needs to take the
APEXes into account. None of these findings justifies replacing system libraries with the
same SONAME.

## How MiSound and the current HAL fit into the integration

MiSound asks for implementation `9d4921da…` on the global session. Its wrapper `e/a.smali`
calls `AudioEffect`, first queries `0x03000005` and then expects `0x04000005` if the first
query passes. In the real capture, creation of the Samsung instance `DAX3_S_3.9.0.0_r2`
succeeded and the first GET returned an invalid parameter. The property
`ro.vendor.audio.dolby.dax.support=true` only unlocked access from the UI. The APK inspected
references the main UUID directly. The games UUID requires its own client for the test;
reusing the main UUID for another engine requires checking the descriptor, parameters and
route selection.

The port already publishes `android.hardware.audio.effect@6.0::IEffectsFactory/default`. The
AIDL plugins export `createEffect/queryEffect` and an AIDL `IEffect`, while the legacy path
loads the `audio_effect_library_t` ABI. To keep the Samsung core, one option is to create a
specific adapter between the legacy effect ABI and an ARM64 AIDL host for the plugin,
validating descriptor, formats, sessions, parameters and FMQ. Another is to study a
compatible AIDL factory for the port. Selecting a HIDL core and AIDL effects at the same time
depends on the HyperOS `FactoryHal` implementation and must be proven before publishing any
`IFactory/default`. Copying `audiohalservice.qti` would also bring in Core, SoundTrigger,
Qualcomm routing and services unrelated to Dolby.

Primary references: [AOSP AIDL loader](https://android.googlesource.com/platform/hardware/interfaces/+/refs/heads/main/audio/aidl/default/EffectFactory.cpp),
[AIDL and HIDL audio interfaces](https://source.android.com/docs/core/audio/aidl-hidl-comp)
and [vendor parameter passing](https://android.googlesource.com/platform/hardware/interfaces/+/7cacd99d7e1acca0dec126e98ba0ac5077a9dcdc/audio/aidl/android/hardware/audio/effect/DefaultExtension.aidl).

This round was static. The device was in recovery. No donor plugin was loaded on the Exynos
during the investigation.

## 21/11/2026: MiSound control over the Samsung DAX3 (working live)

Module `vendor/HyperOS Dolby control`. The user confirmed live that Dolby, profiles and the
equalizer work through the MiSound sound effects, without patching the APK.

**Xiaomi protocol** (`e/a.smali`, same as LineageOS's `DolbyAudioEffect`): GET with
`getParameter(key + 5)`, SET with `setParameter(5, [key, n, values…])`. Keys used: `0` (on),
`0x03000000` (number of profiles), `0x04000000`, `0x0A000000` (profile), `0x0D000000`
(boolean) and `0x01000000` (profile parameter; the equalizer is ID `110`, 20 bands in 1/16 dB,
controls from -6 to +6 dB). App profiles: `0, 1, 2, 8`.

**Samsung DAX3** (`libswdap.so`, `DAX3_S_3.9.0.0_r2`): `getParam`/`setParam` look at the low
16 bits of the ID. GET: `0` profile, `19` on, `21` content proc, `23` selected tuning, `24`
tuning, `25` tuning size, `29` version. SET: `0` profile, `1` stereo widening, `2`–`5` head
tracking (`setHTParam`), `19` on, `20` seek, `21`, `22`, `23`, `26` stream type, `32` audio
flag. There is no equalizer by parameter. `getParam` refuses reads (`-ENOSYS`) until the
effect is ready.

**Samsung proxy.** `libeffectproxy.so` only calls the software sub-effect when the offload
index is 0. HyperOS sends `EFFECT_CMD_OFFLOAD=1` even on mixer outputs, so processing went to
the offload effect on the DSP, and the software DAX3 processed nothing.

**Wrapper `libswdap_hyos.so`** (`src/dap_hyos.c`, plain C, NDK r25c, ARM32 and ARM64):
- opens the original `libswdap.so` and wraps it; `audio_effects_sec.xml` maps the proxy UUID
  (`9d4921da-…`) directly to it, which creates the software DAX3 (`6ab06da4-…`) and returns
  the descriptor with the proxy UUID;
- translates on and profile (`0→0`, `1→1`, `2→2`, `8→3`) and answers the number of profiles
  (9);
- keeps the state for all instances, because AudioFlinger recreates the instance in the HAL
  on every output change without resending parameters (before, the app went back to
  "Original");
- applies the MiSound equalizer after the DAX3: 20 RBJ peaking filters (Q 1.4) at the Dolby
  frequencies from `dax-default.xml`, in float or PCM16, with Dolby on;
- offers a neutral effect with the `misoundfx` UUID (`5b8e36a5-…`), required by
  `android.media.audiofx.MiSound` when `ro.vendor.audio.soundfx.type=mi`; it stores the
  values, answers reads and copies the audio.

**Props** (nezha values): `ro.vendor.audio.dolby.dax.support=true` enables Dolby in the app;
`ro.vendor.audio.soundfx.type=mi` picks `MiSoundUtils`. Without it, the app uses
`PiscesDiracUtils` and closes with `ClassCastException` when the active effect is "Original".
With no supported effect at all, the app closed with `NullPointerException` (a bug in the app
itself).

Limitations: the "MiSound" effect appears in the selector, but is neutral (the real
`misoundfx` depends on the Qualcomm PAL); with Dolby on, audio does not use the offload
output; the wrapper state lives in the HAL and returns to the default when it restarts, until
the app reapplies it. Validation with the vendor installed pending.
