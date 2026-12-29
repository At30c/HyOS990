# 120 Hz on the LineageOS vendor base (29/11/2026)

## Symptom

The user reported that the panel stays at 60 Hz, even at FHD+ with 120 Hz chosen in Settings.

## What the device showed

- The Exynos HWC announces these modes (SurfaceFlinger ids):

  | id | Resolution | Refresh rate |
  |---|---|---|
  | 0 | 1440x3200 | 60 Hz |
  | 1 | 1080x2400 | 120 Hz |
  | 2 | 1080x2400 | 96 Hz |
  | 3 | 1080x2400 | 60 Hz |

  All modes are in group 0. 120 Hz exists only at FHD+, which is a Samsung panel limit, as on
  One UI.
- DisplayModeDirector produced the right policy at FHD+ with 120 chosen: size vote 1080x2400,
  `baseModeId=4`, render 0–120.
- SurfaceFlinger logged `setDesiredDisplayModeSpecs` but kept the policy `defaultModeId=0`, 0–60.
  The panel stayed at 1440x3200 60 Hz, because the dump showed
  `mode override by MisfDebugEnhance: yes, 2736`.
- `service call SurfaceFlinger 1035 i32 1` (the AOSP debug "set active mode") switched the panel
  to 1080x2400 120 Hz. So the HWC and panel path works.
- `service call SurfaceFlinger 1035 i32 -1` cleared the override. From then on SurfaceFlinger
  followed DisplayManager again: `setDesiredMode … 120.00 Hz`.

## Cause

- In `libmisurfaceflinger.so`, `MiSurfaceFlingerImpl::enableSmartDfps(int)` stores line `2736`
  and sets the "display mode set by debug enhance" flag. That flag makes SurfaceFlinger ignore the
  DisplayManager policies.
- Its only entry point is Xiaomi SurfaceFlinger transaction **31037** (0x793d). It is gated only
  by `persist.sys.miui_optimization`, which defaults to true. This was decoded from the
  `onTransact` jump table (`code - 31023`, half-word entries at 0x2ef74).
- `miui-services.jar` `DisplayFeatureManagerService` sends 31037 in two cases:
  - in `onBootPhase(1000)` when `FPS_SWITCH_DEFAULT` is false, with `getScreenDpiMode()`
    (`persist.vendor.dfps.level`, or else the default fps);
  - on the IDisplayFeature callback 10037. Our HAL sends no callbacks.
- `FPS_SWITCH_DEFAULT` is `SystemProperties.getBoolean("ro.vendor.fps.switch.default", false)`.
  The property is `true` on the device, but on the LineageOS vendor it was labeled
  `vendor_default_prop`. system_server may not read that type:
  `avc: denied { read } … scontext=u:r:system_server:s0 tcontext=u:object_r:vendor_default_prop:s0`.
  So system_server read false, and at boot completed it pinned the current mode, 1440x3200 60 Hz.
- On the HyperOS donor these properties are `vendor_displayfeature_prop`, a public vendor
  property type that system_server, SurfaceFlinger, platform_app and system_app may read.

## Fix

The module `platforms/exynos990/port/vendor/Display feature properties on LineageOS` applies to the LineageOS base
only, at priority 893, after `vendor/Xiaomi display feature HAL`. It does three things:

1. Declares `vendor_displayfeature_prop` with the `property_type`, `vendor_property_type` and
   `vendor_public_property_type` attributes.
2. Copies the donor's 163 context entries (`property_contexts.txt`), without `ro.boot.*` and
   `init.svc.*`.
3. Grants the donor's permissions that exist in this policy:
   - read: system_server, platform_app, priv_app, system_app, surfaceflinger, shell, mediacodec and
     hal_light_default;
   - read and set: vendor_init, hal_graphics_composer_default and hyos_displayfeature.

It refuses a second application, a type that is already declared and a context that is already
present.

Checks:
- applied once to a copy of the port policy; the second application was refused;
- `secilc -N` compiles the full policy;
- the neverallow failures without `-N` are the same with and without the module, all from
  earlier modules and the LineageOS vendor.

## Pending

- Device validation after installing the new ROM:
  - the dump must show `mode override by MisfDebugEnhance: no`;
  - switching to FHD+ and 120 Hz in Settings must put the panel at 1080x2400 120 Hz.
- After the override was cleared, choosing 60 Hz at FHD+ produced
  `applyRefreshRateSelectorPolicy: Preferred mode 0 is disallowed` and the mode did not change.
  The scheduler prefers the 1440x3200 60 Hz mode, which the FHD+ policy disallows. This matches the
  group/resolution comparison described in `docs/surfaceflinger-refresh-rates.md`. It still has
  to be checked on the new ROM.

## Device validation (29/11/2026)

After installing the 03:06 build (`HyOS990_y2slte_20261129.zip`, SHA-256 `5afa96f7…e33f`), the
first boot showed:
- `ro.vendor.fps.switch.default` with context `vendor_displayfeature_prop`;
- the SurfaceFlinger dump with `mode override by MisfDebugEnhance: no, 0`;
- the active mode 1080x2400 at 120 Hz, with `peak_refresh_rate=120`.

`scripts/device_check.sh` reported 36 PASS, 3 WARN and 0 FAIL
(`out/device-check/20261129T061549Z`). Still to check: choosing 60 Hz at FHD+, which earlier gave
`Preferred mode 0 is disallowed`.

## 60 Hz ignored at FHD+ (27/12/2026)

Owner's report on 0.4.4: the panel stays at 120 Hz with 60 Hz chosen in Settings. This was the check left pending above.

- HyperOS writes 60 to `miui_refresh_rate`, `user_refresh_rate` and `peak_refresh_rate`, and `DisplayModeDirectorImpl`
  (miui-services.jar, `updateMiuiRefreshRateSettingLocked`) turns it into `PRIORITY_MIUI_REFRESH_RATE` as a render
  vote (`Vote.forRenderFrameRates(0, 60)`). The policy reached SurfaceFlinger as default mode 3, physical 0–inf,
  render 0–60, and its selector kept only mode 3 (1080x2400 60 Hz) as a primary frame rate.
- Each time, SurfaceFlinger logged `applyRefreshRateSelectorPolicy: Preferred mode 0 is disallowed` and kept
  1080x2400 at 120 Hz. Mode 0 is 1440x3200 60 Hz.
- The modes come from the LineageOS HWC3 (`android.hardware.composer.hwc3-service.slsi`), not from our Composer3 bridge
  (that one wrapped the Samsung HWC2 module, which the LineageOS vendor does not have). The HWC3 puts all four modes in
  group 0. The HyperOS SurfaceFlinger tells resolutions apart by group, as on Xiaomi's Qualcomm phones, so with one
  group its scheduler proposed the 1440x3200 60 Hz mode for a 60 Hz FHD+ policy.
- Fix: `platforms/exynos990/port/vendor/HWC config groups per resolution` patches the CONFIG_GROUP case of
  `ExynosDisplay::getDisplayAttribute` in `libexynosdisplay.so` (vaddr 0x65658; the struct holds the vsync period at +32,
  width +36, height +40, DPI +44/+48, groupId +52) to return the width >> 8: 4 for 1080x2400, 5 for 1440x3200, below
  256 because the Xiaomi filter reads the group as one byte. The HWC keeps its own groupId for its mode changes. The
  module checks the SHA-256 of the library before (`ae60ade3…`) and after (`f0aafe00…`). The same idea was in our
  Composer3 bridge (`display_config_groups.h`).
- Tested on the S20+ (27/12, KernelSU test module binding the patched library before the HWC starts, then a reboot):
  SurfaceFlinger lists group 4 and 5; 120 → 60 → 120 → 60 at FHD+ sets modes 1, 3, 1, 3; QHD+ sets mode 0 and FHD+
  mode 3 again; no refused policy.

## "Adaptive refresh rate Pro" (29/12/2026)

Display & brightness offers "Taxa de atualização adaptativa Pro" on the S20+ because the nezha product
build.prop sets `ro.display.enable_pwm_switch=true`; the M21s donors (amethyst, rodin) do not. On nezha it
switches the LTPO panel between PWM dimming and DC dimming (its Settings description: "true enables PWM,
false switches back to DC"):

- Settings (`MiuiDisplaySettings`, preference `mimotion_pwm_enable`) stores Secure `mimotion_pwm_enable`
  (2 = PWM/"Pro" on, 1 = DC) and sends `DisplayFeatureManager.setScreenEffect(20, on ? 0 : 1)`.
- `DisplayModeDirectorImpl.updateSystemRequestVote` (miui-services) votes
  `PRIORITY_SYSTEM_REQUESTED_MODES` with the ARR modes (PWM) or the DC modes; `LocalDisplayAdapter` puts a
  mode in the ARR list when its refresh rate differs from its vsync rate (variable refresh), otherwise in
  the DC list.
- On the S20+ every mode is a DC-list mode (no ARR, `hasArrSupport false`), the HyOS990 DisplayFeature HAL
  ignores effect 20, and the panel has no DC dimming: off (as found, value 1) the switch did nothing (vote
  `[1, 2, 3, 4]`, all FHD+ modes); on, it would have voted an empty ARR list.
- `platforms/exynos990/port/product/No PWM dimming switch` sets `ro.display.enable_pwm_switch=false`:
  Settings hides the switch and `DisplayModeDirectorImpl` (`mEnablePwmSwitch`) makes no such vote.
