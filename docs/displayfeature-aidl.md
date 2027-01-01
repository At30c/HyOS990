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

## Android color modes and GPU composition (01/01/2027)

The HyperOS color schemes, color temperature and reading mode all reach this HAL and end in the mDNIe
(checked on the S20+ on 01/01/2027: scheme `mode <- 4/2`, temperature mode 23, reading mode as
`night_mode` 1..6; the SurfaceFlinger color matrix stayed identity and every layer stayed `DEVICE`).
The Android color mode of ColorDisplayService is a separate path: in BOOSTED (1),
DisplayTransformManager writes `persist.sys.sf.color_saturation=1.1` and SurfaceFlinger applies a
saturation matrix to the whole screen. The Exynos HWCs cannot apply a color transform
(`colorTransformHint: 1`), so every layer is then composed on the GPU. On the M21s (`display_color_mode`
1) a game lost a third of its frames to it: 40.7 FPS on average, against 56.5 FPS with the matrix off
(`devices/f41/AGENTS.md`). The base module `product/No boosted color mode` adds a static RRO
(`HyosColorModesOverlay`, priority 999) with the color modes of the donor's common overlay minus 1, so
ColorDisplayService falls back to NATURAL (saturation 1.0) even when the saved mode is 1; the S20+
already had the same list from `Stock display calibration` (27/11/2026). Tested on the M21s with the
RRO bind-mounted in `/product/overlay`: saved mode 1, resolved mode 0, saturation 1.0, identity matrix,
`DEVICE` layers. What still uses the SurfaceFlinger matrix, and the GPU, while it is on: the Android
night light, color correction and inversion, grayscale and extra dim; background blur (the HyperOS lock
screen, for example) is always composed on the GPU.

## Color temperature (01/01/2027)

"Temperatura de cor" (Settings `ScreenColorBitMapView`, a color map) did nothing on either device: the HAL
ignored `SCREEN_UNLIMITED_COLOR` (23). `DisplayFeatureManagerService.handleUnlimitedColorLevelChange` sends it
with `mColorSchemeCTLevel`, which is `Settings.System screen_color_level`: 1 warm, 2 standard, 3 cool from the
preset buttons, or the picked color as ARGB (`ScreenColorAlgorithm.encode`: the pixel through Lab with a log
chroma, `0xFF000000 | R<<16 | G<<8 | B`). The same value comes with the scheme modes 0-2.

The HAL now maps both to the Samsung `whiteRGB` offsets (`whiteOffsets`): the presets keep `0 -6 -18` /
`-18 -6 0`; a color lowers every channel below the brightest one by a quarter of the difference, at most -30
(Exynos 9611 driver limit; the 990 driver accepts -40). Warm 255/212/184 gives `0 -11 -18`.

- M21s: the 9611 driver dropped `whiteRGB` outside the AUTO mode (`if (mdnie->mode != AUTO) return count;`),
  so the map only worked in Vivid; tested live in Original PRO (NATURAL): the HAL wrote `-17 -12 0` and the
  driver logged the store but kept the table. In Vivid the owner saw the change (01/01/2027). Kernel patch
  `0046` of the 9611 series applies the offsets on the white of DYNAMIC, STANDARD and NATURAL too: with it
  (local build, boot written with dd and read back, HAL bound live) the owner saw the temperature work in
  Saturated and Original PRO as well (01/01/2027).
- S20+: the 990 driver stores the offsets (`props.def_wrgb_ofs`) without a mode check; to be checked there.

## Sunlight mode (01/01/2027)

HyperOS sunlight mode ("Luz do sol", `miui-services` `SunlightController`: manual brightness below
`mThresholdSunlightNit`, more than 12000 lux for 5 s) only raised the brightness, through
`DisplayPowerControllerImpl.notifySunlightStateChange(boolean)`; nothing reached this HAL. The Samsung mDNIe has an
outdoor table selected by its `lux` node from 40000 (`get_hbm_index`; `hbm_table` = `LOCAL_CE` on the M21s ea8076;
`props.hbm` on the 990 driver), which One UI uses in direct sun.

- `port/system_ext/Sunlight mode outdoor contrast` (priority 43, after `No Qualcomm servicetracker`, which rebuilds the
  same `miui-services.jar`): `notifySunlightStateChange` also calls
  `DisplayFeatureManager.setScreenEffect(SCREEN_SUNLIGHT 8, active, 0)`.
- The HAL maps `SCREEN_SUNLIGHT` to `lux` 40000 / 0. The M21s vendor leaves `lux` `root:root 0664` (the other mDNIe
  nodes go to system), so the init file chowns it on boot.

Tested live on the M21s (HAL and jar bound, zygote restarted): `service call displayfeature 1 i32 8 i32 1 i32 0 null`
(the same `IDisplayFeatureManager.setScreenEffect` the patched method calls) gave `setFeature(display 0, mode 8, value
1)`, `lux <- 40000`, the driver log `lux_store: 40000` and `lux` 1 (outdoor table); value 0 set it back. The first try
failed with EACCES on `lux` until the chown. system_server booted with the rebuilt jar. Still to see in direct sun:
the controller itself sending it.

On the M21s the outdoor table made no visible difference indoors (owner, 01/01/2027: the table on, then five
3 s off/on cycles over a dark photo in the Gallery, each switch confirmed by `lux` 0/1 and the driver log
`LOCAL_CE`). The ea8076 `LOCAL_CE` differs from `AUTO_UI` only in the local contrast block (its enable bit, one byte
of sequence 5 and 33 parameters of sequence 6): no color, gamma or white change. On the M21s 100 % manual brightness
is already the panel maximum (365), so the visible part of sunlight mode there stays the automatic jump to full
brightness. The module is kept (owner) to test the 990 outdoor table on the S20+.
