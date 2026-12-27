# Xiaomi IDisplayFeature on the Samsung mDNIe

Date: 27/11/2026. State: installed; reading mode, black and white and color temperature validated live on 27/11/2026 (fixed HAL bind-mounted, not yet in the images).

## Why

The HyperOS `DisplayFeatureManagerService` (miui-services.jar) sends the screen effects of
Settings > Display (color scheme, reading mode, monochrome, game and HDR states) to
`vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default` (AIDL V2; HIDL `@1.0` as a
fallback). On 27/11/2026 the lookup was denied (`default_android_service`): no such HAL exists on
the S20+, so those settings did nothing.

## Interface

Codes from the donor `vendor.xiaomi.hardware.displayfeature_aidl-V2-ndk.so` proxy, hash
`206b32f23c3285cb6e642221d5d9ca00d2bb8642`; all methods return void:

| Code | Method |
|---|---|
| 1 | `notifyBrightness(int)` |
| 2 | `registerCallback(int, IDisplayFeatureCallback)` |
| 3 | `sendMessage(int, int, String)` |
| 4 | `sendPanelCommand(String)` |
| 5 | `sendPostProcCommand(int, int)` |
| 6 | `sendRefreshCommand()` |
| 7 | `setFeature(int displayId, int mode, int value, int cookie)` |
| 8 | `setFunction(int, int, int, int)` |
| 9 | `sendGamePkgName(int, int, int, String)` |
| 10 | `unregisterCallback(int, IDisplayFeatureCallback)` |

Modes of `setFeature` (`miui.hardware.display.DisplayFeatureManager`): `SCREEN_ADAPT` 0,
`SCREEN_ENHANCE` 1, `SCREEN_STANDARD` 2, `SCREEN_EYECARE` 3, `SCREEN_MONOCHROME` 4,
`SCREEN_SUNLIGHT` 8, `SCREEN_NIGHTLIGHT` 9, `SCREEN_HIGHLIGHT` 11, `SCREEN_GAME_HDR` 19,
`SCREEN_UNLIMITED_COLOR` 23, `SCREEN_EXPERT` 26, `SCREEN_TEXTURE_COLOR` 31, `TRUE_TONE` 32,
`SCREEN_RHYTHMIC` 54, `SCREEN_GRAYSCALE_STATE` 56, `SCREEN_POWER_SAVE_MODE` 74,
`SCREEN_SUPER_SAVE_MODE` 75.

## Mapping (mDNIe, `/sys/class/mdnie/mdnie`, `sysfs_lcd_writable`)

| Xiaomi | Samsung |
|---|---|
| `SCREEN_ADAPT` (adaptive) | `mode` 4 (AUTO; no ambient adaptation: nothing feeds `lux`) |
| `SCREEN_ENHANCE` (vivid) | `mode` 0 (DYNAMIC) |
| `SCREEN_STANDARD` (sRGB) | `mode` 2 (NATURAL) |
| `SCREEN_EYECARE` value (0..255, `nezha.xml` min 50, max 255, default 91, ramped in small steps) | `night_mode "1 <round(value*10/255)>"`, written only when the level changes; 0 → `"0 0"` |
| value of modes 0–2 (`screen_color_level`: 1 warm, 2 standard, 3 cool) | `whiteRGB` `"0 -6 -18"` / `"0 0 0"` / `"-18 -6 0"` (offsets −40..0; the driver applies them only in AUTO, as One UI offers white balance only in Vivid) |
| `SCREEN_TEXTURE_COLOR` 31 (`screen_texture_color_type`: 0 colors, 1 light colors, 2 black and white) | 2 → `accessibility` 4; 1 is not mapped (no saturation node) |
| `SCREEN_MONOCHROME` | `accessibility` 4 (GRAYSCALE) / 0, combined with the black and white reading mode (grayscale while either is on) |

Every other mode, function and message are only
logged (tag `HyOS-DisplayFeature`): the value ranges must be read from a device log before they
are mapped. Callbacks are kept but nothing
is reported yet.

## Module

`port/vendor/Xiaomi display feature HAL` (LineageOS base; Exynos 990 and, since 27/12/2026, Exynos 9611, where the mDNIe nodes are labeled sysfs_mdnie_writable): service, rc, VINTF fragment (V2), the
`hyos_displayfeature` domain (servicemanager, system_server and surfaceflinger clients, mDNIe
nodes).

## To check on the device

`logcat -s HyOS-DisplayFeature DisplayFeatureManagerService` while changing the color scheme,
the reading mode level and monochrome; `cat /sys/class/mdnie/mdnie/{mode,night_mode,accessibility}`.

## Device test (27/11/2026)

- First build: the reading mode flickered between a strong and a faint tint. HyperOS ramps the
  `SCREEN_EYECARE` value (1, 2, 4 ... every ~16 ms) and the HAL took values below 11 as a direct
  level and the rest on 0..255, so the ramp jumped across the two scales. Fixed with a single
  0..255 scale and writes only on a level change.
- Black and white of the reading mode arrives as `SCREEN_TEXTURE_COLOR` 31 value 2 (it never used
  `SCREEN_MONOCHROME`); now mapped to the grayscale.
- Warm/standard/cool arrive as the value of modes 0–2 and are now applied through `whiteRGB`;
  the user confirmed warm and cool.
- About 2 s after the reading mode is switched on, `DisplayFeatureManagerService` also ramps it
  through the rhythmic eye care (`onRhythmicEyeCareChange`, mode 54); the effect stays on.
- Live test method: the fixed binary was served from a tmpfs (the `/data` bind is `nosuid`, which
  blocks the domain transition) bind-mounted over `/vendor/bin/hw/...` and the service restarted.
