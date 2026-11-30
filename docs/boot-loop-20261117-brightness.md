# system_server loop caused by the brightness table — 17/11/2026

The 32 dp height was confirmed on the device (96 px) and still looked flattened. The next
revision uses 38 dp for the default and portrait heights, keeping the cutout and the inner
padding.

## Overlay calibration patch

The module `product/Stock display calibration` runs in `apps` after the physical curve is
prepared. In `AospFrameworkResOverlay`, it uses the Samsung tables of 30 lux thresholds and
31 nit values, plus the default 0.48235294 and the dim level 0.16078432. The alternative
Xiaomi backlight array is left empty. The existing positive minimum follows the first lit
point of the 800-nit XML.

In `DevicesAndroidOverlay`, it applies the Samsung framework's top and bottom radii of 32 dp,
the default height of 24 dp and the portrait height of 4.647980 mm from the stock Product,
plus the central camera cutout. In the previous revision of `DevicesOverlay`, the capture on
the device showed that the stock 0 dp padding left the clock and icons too close to the top
and sides. The revision keeps the original corner margin of 100 px and uses 5 dp at the top
to approach the 20 px at the bottom at the observed density. WindowManager logged a bar and
cutout inset of 78 px.

The current revision keeps 38 px of top padding and 20 px of bottom padding in
`DevicesOverlay.apk`. The side margin `rounded_corner_content_padding` goes from 100 px to
24 dp, the value referenced in the Samsung SystemUI by
`android:dimen/preference_breadcrumbs_padding_end_material`. Samsung does not declare
`cut_out_center_y` or `status_bar_padding_bottom` in SystemUI, so their HyperOS values stay.
The default and portrait height of 38 dp was tested in `DevicesAndroidOverlay.apk`. The
capture on the device showed 114 px in that revision. After the report of smaller icons, the
module goes back to keeping the donor's original 144 px.

The three APKs recompiled in isolation and were inspected with AAPT2. The builder signs the
outputs in the apps stage. Activation of the overlays and the appearance on the device still
need to be tested after generating and installing the Product.

## Inventory of the Product overlays

The inventory in `out/analysis/product-overlays.pw89aS/` covers the 84 local APKs and 1,301
resource entries. `inventario.tsv` identifies the APK, package, target and state queried by
package name on the device. `recursos-por-overlay.txt` lists the resources of each APK. The
folders `manifestos/` and `recursos/` hold the full AAPT2 dumps, with values and variants.
The per-package state can be shared between alternative APKs with the same package name.

- `AospFrameworkResOverlay.apk` wins on the device for the automatic brightness tables in
  lux, nits and backlight. The nits table goes up to 3500 and the backlight one up to 16383.
  It also defines the default brightness, limits, ramps and the 60 Hz refresh peak.
- `FrameworksResCommon_Sys.apk` contains competing automatic tables. On the device it
  provides `config_screenBrightnessDoze=17`.
- `MiuiFrameworkResOverlay.apk` targets `com.miui.rom` and declares Xiaomi resources for doze
  brightness, auxiliary sensors, smoothing, HBM and manual brightness animation. The
  framework's lookup by name for the HBM and doze nits resources failed. The actual use is
  still open.
- `DevicesAndroidOverlay.apk` configures the doze component and wallpaper support in AOD.
  `SystemUIResCommon_Sys.apk` declares support for the doze state. These entries do not
  replace the main table.

The Product automatic curve is an additional Xiaomi calibration source and must be checked
after testing the 800-nit XML. The audit did not change APKs or the device.

## Check of the installed Product after the boot fix

The user confirmed that blur is back. The installed JAR matches the port's (`cd6b1ce4…`), but
the active XML in `/product/etc/displayconfig/display_id_0.xml` has hash `71949a14…` and keeps
the Xiaomi 3500-nit curve and HBM at 0.374862654. The local XML (`8c1710c2…`) ends at 800
nits. `cmd overlay lookup --verbose` pointed to `AospFrameworkResOverlay.apk` for the default
brightness 0.055853985, the limits 0.000366256 and 1.0 and the automatic brightness levels.
The legacy backlight/nits arrays come from the Samsung RRO in the vendor. Validate the
current Product before recalibrating the overlay resources.

## Capture and result

With the device in TWRP, the four slots of `cache/hyos990-logs`, pstore, the bootlog
persisted in DATA and the recent tombstones were copied via ADB, without rebooting or writing
partitions. The capture is in `out/diagnostics/boot-loop-20261117.avLraW/`.

Both fixes from the previous attempt worked: zygote finished preloading 18,820 classes and
neither the `CHECK` on `media_profiles_vendor.xml` nor the missing symbol `WriteStringToFd`
reappeared. The current blocker is a fatal, repeated exception in the `system_server`
process, thread `android.display`:

```text
IllegalStateException: Min or max values are invalid;
raw min=-1.0; raw max=0.029605664;
backlight min=3.66256E-4; backlight max=1.0
```

The stack goes through `DisplayDeviceConfig.constrainNitsAndBacklightArrays`,
`loadBrightnessMapFromConfigXml` and `DisplayManagerService`. The process dies and zygote
recreates it, forming the observed loop.

## Cause

The Samsung API30 overlay `vendor/overlay/framework-res__auto_generated_rro_vendor.apk`
provides `config_screenBrightnessBacklight` on the legacy integer scale, with 272 points from
0 to 486. In the recent framework, zero becomes the float sentinel -1 and 486 becomes
0.029605664, so the table does not cover the allowed range up to 1.0 and the framework
aborts.

The HyperOS base already has a valid float table, from 0.000366256 to 1.0, in
`product/etc/displayconfig/display_id_4630946639341352083.xml`. It was not selected because
that is the physical ID of the Xiaomi panel; the local Composer does not export
identification data and SurfaceFlinger registered the Samsung panel as physical ID 0. The
AOSP implementation confirms that, in the absence of a display-specific configuration, the
fallback reads the global arrays and requires them to cover the full limits:
https://android.googlesource.com/platform/frameworks/base/+/c970b02ee091da26e7b8721a2e0867827355aa8f/services/core/java/com/android/server/display/DisplayDeviceConfig.java

## Later validation on the device

After the system started booting, the live reading showed that the previous solution removed
the abort, but did not handle brightness correctly:

- `DisplayDeviceConfig` loaded `product/etc/displayconfig/display_id_0.xml`, but the file was
  still the Xiaomi panel curve: 1..3500 nits and HBM transition at 0.374862654;
- `dumpsys lights` found the AIDL HAL and lights 0..7, but every display update ended in
  `UnsupportedOperationException` inside `android.hardware.light.ILights.setLightState`;
- the running process is `vendor.samsung.hardware.light-service`. The Samsung HAL receives
  the display through the Binder extension `vendor.samsung.hardware.light.ISehLights`, with
  an additional raw brightness integer; the HyperOS framework only called the AOSP
  interface;
- the kernel rejected values such as 1280000 and 130000 because the panel only accepts
  0..48600.

The immutable stock overlay of the SM-G986B has two 272-point tables:
`config_screenBrightnessBacklight`, 0..486, and `config_screenBrightnessNits`, 2..800. They
are the correct reference for the S20+ panel.

## Current fix

The module `product/Samsung brightness compatibility`, priority 35, now decodes the stock
overlay with `apktool` and generates the normalized 272-point curve in
`product/etc/displayconfig/display_id_0.xml`. The physical zero is represented by the
smallest lit float of the base, since Android reserves zero for the screen off. The curve
ends at 1.0/800 nits and does not import the HBM nor the density of the Xiaomi panel. The
module strictly recognizes and migrates the old XML and refuses to overwrite another
diverging file.

The new compilable module `system/Samsung SehLights compatibility`, priority 20 and after the
platform signature, recompiles the `services.jar` already modified by the port. Only the
display-type light uses the `ISehLights` extension; LEDs and other lights stay on the AOSP
call. The float level is converted directly to 0..486, clamped at both ends. The 19/11 test
with the panel on showed that an input of 8429 resulted in 842900 in the driver. The
backlight scale is 100 internal units per HAL unit, with an internal limit of 48600. Capture
in `out/diagnostics/brilho.9t8rMs/teste-tela-ligada.txt`.

The idea and the protocol were checked against the patch `Backport legacy SehLights HAL
code`, by Salvo Giangreco, in UN1CA/ShitStockModOrSomething, GPL-3.0-or-later. This
project's implementation is a minimal Binder bridge rewritten for the HyperOS 17 structure;
the authorship and license of the reference remain declared in the code.

`tests/test_display_brightness.sh` covers the 272 points, the extremes, migration,
reapplication and rejection. The real generation from the overlay resulted in SHA-256
`8c1710c2e108f03e051a822026d766eeb0f689733728e428addb104b72903475`.
The `services.jar` was recompiled in isolation with 23,791 classes and SHA-256
`7b0c3d96dcb14a020a9fa871f4d46abc880fd197d8e8eef310cba45a94de4bb3`;
the log is in `out/logs/tests/sehlights-20261117T192402Z.log`.

## Boot regression after installing SehLights

The live crash buffer, preserved in `out/diagnostics/bootloop-sehlights.3i3qGU/crash.txt`,
shows `VerifyError` in `setLightUnchecked` in the `MiuiLightsService` constructor. Register
`v0` had conflicting types. The handler expected the String tag and the bridge reused the
same register for the integer level. The recipe now reserves `v6` as its own local. The test
on the device after regenerating the system image is still pending.

## Blur

Global blur is not disabled. In the live capture, `persist.sys.background_blur_setting=1`,
`persist.sys.background_blur_supported=true` and
`ro.surface_flinger.supports_background_blur=1` were active. `BlurController` confirmed
cross-window blur support and the control panel logged, while opening,
`setBackgroundBlurMode`, `enablePassWindowBlur`, blur radius 12 and Xiaomi glass radius 145.
RenderEngine selected `KawaseDualFilterV2`.

So no new global prop was applied: it would duplicate a configuration that already works. If
the effect is missing only in the launcher, recents, a folder or a specific screen, that
consumer must be analyzed separately. The message
`backgroundBlur mergeSnapshot if(!mSnapshot && mSurfaceTex)` remains as a secondary hint for
that case, not as proof of a global failure.

In this revision base, images and package were not rebuilt, and there was no flash or reboot.
To integrate the two modules, the user must run:

```bash
./build.sh y2slte --from base --to images --fast
```

## Context of the old logs

The audio, OMX, geoTrans and DRM ABI conflicts mentioned in the original capture were
independent of this brightness failure. Later fixes in the project handled audio and the
OMX/Codec2 seccomp policy; this document must not be used as the current inventory of those
failures. The conclusion that remains valid is that they did not cause the
`DisplayDeviceConfig` exception nor the incompatibility between `ILights` and `ISehLights`.
