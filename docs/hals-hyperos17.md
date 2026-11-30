# HALs (drivers) and HIDL support in HyperOS 17

Check of 13/11/2026 on the extracted HyperOS 17 (`nezha OS4.0.5.0.XPACNXM`)
and the S20+ vendor (`SM-G986B`, firmware `G986BXXSNHYB1`). Nothing was tested on the
device; the goal is to find out whether the Android 17 framework still talks to the
HIDL HALs of the Samsung vendor.

## Summary

- **HIDL is still supported by the HyperOS 17 framework.** The runtime
  (`libhidlbase`, `libhidltransport`, `android.hidl.*`) is present; the
  `hwservicemanager` lives in `system_ext/bin` (with a link in `system/bin`), is
  started by `init.rc` and stays active because the system_ext manifest
  declares `android.hidl.manager`. It only shuts itself down when no
  manifest declares that manager.
- **In the compatibility matrices, HIDL is only accepted at levels 7 and 8**
  (Android 13 and 14). HyperOS only ships levels 7, 8, 202404, 202504 and 202604;
  levels 5 and 6, which AOSP still keeps, were removed. Levels 2024+ are
  AIDL only.
- **The S20+ vendor is Android 11:** `ro.vendor.build.version.sdk=30`,
  `ro.vndk.version=30`, `target-level="4"` in the manifest. It declares 85 HIDL HALs and
  6 AIDL ones (`light`, `power` and four from Samsung).
- **Main blocker: VNDK v30.** HyperOS only ships
  `system_ext/apex/com.android.vndk.v34.apex`. Without VNDK 30, the vendor HAL
  processes cannot load their libraries. The user's UN1CA fork solves this with the
  `com.android.vndk.v30.apex` from another Samsung firmware (Galaxy A73,
  `a73xqxx`), fixed (for example, with `libcgrouprc.so`).

## Vendor HALs and framework clients

The "HIDL client" column indicates whether HyperOS still has code that talks to that
HIDL version (interface string found in binaries, libraries, JARs or
APEX). The "Level 7 matrix" column indicates whether the vendor version is accepted at the
oldest available level.

| HAL | Vendor | HIDL client in HyperOS | Level 7 matrix | Status |
|---|---|---|---|---|
| graphics.composer | HIDL 2.3 | Yes (`composer@2.3`) | 2.1 to 2.4 | OK |
| graphics.allocator / mapper | HIDL 2.0 / 2.1 | Yes (2.0 to 4.0 / 2.0 to 4.0) | accepted | OK |
| camera.provider | HIDL 2.6 | Yes (`cameraserver`, 2.4 to 2.6) | 2.4 to 2.7 | OK |
| audio / audio.effect | HIDL 5.0 | **No**: only `libaudiohal@6.0`, `7.0`, `7.1` and AIDL | only 6.0 and 7.0 | **Breaks**; the fork uses `libaudio-hidl-vndk30-compat.so` |
| keymaster | HIDL 4.0 | Yes (`services.jar`, lib 3.0 to 4.1) | 3.0 and 4.0 to 4.1 | OK |
| gatekeeper | HIDL 1.0 | Yes | 1.0 | OK |
| health | HIDL 2.0 / 2.1 | Yes (`services.jar`) | AIDL only | Client exists, matrix does not accept |
| thermal | HIDL 1.0 / 2.0 | Yes | 2.0 | OK |
| sensors | HIDL 2.0 | Yes | 1.0 and 2.0 to 2.1 | OK |
| gnss | HIDL 2.1 | Yes (`framework.jar`) | 2.0 to 2.1 | OK |
| power | AIDL | Yes; there are also HIDL 1.0 to 1.3 libs | AIDL 2 to 3 | Check Samsung's AIDL version |
| light | AIDL | (AIDL) | AIDL 1 to 2 | OK |
| vibrator | HIDL 1.3 | **Not found** | AIDL only | **Likely breaks** |
| usb | HIDL 1.3 | Yes (`services.jar`) | 1.0 to 1.3 | OK |
| biometrics.fingerprint | HIDL 2.1 | Yes | 2.1 to 2.3 | OK |
| biometrics.face | HIDL 1.0 | Yes (`services.jar`) | 1.0 | OK |
| radio / radio.config | HIDL 1.2 to 1.4 / 1.1 | Yes (`framework.jar`, lib 1.0 to 1.6) | 1.2 and 1.6 / 1.1 and 1.3 | OK |
| secure_element | HIDL 1.2 | Yes (`SecureElement.apk`) | 1.0 to 1.2 | OK |
| soundtrigger | HIDL 2.0 | Yes (`services.jar`) | only 2.3 | Client exists, matrix does not accept |
| drm / cas | HIDL 1.3 / 1.2 | Yes | 1.3 to 1.4 / 1.1 to 1.2 | OK |
| media.c2 / media.omx | HIDL 1.0 / 1.0 | Yes | accepted | OK |
| wifi | HIDL 1.4 | Yes (APEX `com.android.wifi`) | 1.3 to 1.6 | OK |
| wifi.supplicant / hostapd | HIDL 1.3 / 1.2 | Yes (APEX `com.android.wifi`) | AIDL only | Client exists, matrix does not accept |
| bluetooth (+ BT audio 2.0) | HIDL 1.0 | Yes (APEX `com.android.bt`) | 1.0 to 1.1 | OK |
| nfc | HIDL 1.2 | Not found in system (check APEX/NFC app) | 1.2 | Check |
| neuralnetworks | HIDL 1.3 | Not found | 1.0 to 1.3 | NNAPI deprecated; low impact |
| memtrack | HIDL 1.0 | Only in VNDK v34 (vendor side) | AIDL only | Low impact (memory statistics) |
| dumpstate | HIDL 1.1 | Not found | AIDL only | Low impact (bug reports) |
| configstore, radio.deprecated | HIDL | — | not listed | Obsolete; ignored |

## What this implies for the port

1. **VNDK v30** must be included in the port's system_ext. Source already used by the
   fork: the Galaxy A73 APEX, with fixes.
2. **Compatibility level:** the vendor's `target-level="4"` does not exist in
   HyperOS. For the HIDL HALs to be accepted by the VINTF checks, the minimum is
   level 7, and even then audio 5.0, soundtrigger 2.0, health, memtrack,
   dumpstate, supplicant and hostapd are left out of the matrix. Evaluate whether the port adjusts
   the vendor manifest or adds old matrices to the framework.
3. **Audio 5.0:** no `libaudiohal@5.0` in the framework. The fork solves it with
   `libaudio-hidl-vndk30-compat.so` in the vendor; another option would be to bring
   `libaudiohal@5.0` from an older AOSP.
4. **HIDL vibrator 1.3:** no client in the framework; it needs an AIDL vibrator
   HAL (an adapter over the HIDL one, or a new one).
5. **NFC:** confirm where the client lives in HyperOS.

## Existing work: the user's AIDL graphics chain

The user's UN1CA fork (`../ShitStockModOrSomething`) has the module
`platform/exynos990/patches/graphics_aidl` (version 3.0, author At30c,
GPL-3.0-or-later; files derived from AOSP under Apache-2.0), with prebuilt binaries
in `prebuilts/exynos990/graphics_aidl/`. It installs, on top of the original
Exynos 990 drivers (Gralloc1 and HWC2):

- AIDL allocator v2 and Stable-C mapper;
- AIDL Composer3 V5, with native HD/FHD/QHD modes and HDR (HDR10, HDR10+, HLG);
- the original HIDL allocator stays installed, because the camera is still a direct
  HIDL client.

It has already been tested on the S20+ with Android 17. User decision (13/11/2026): copy the
source code into HyOS990. It is in `modules/exynos990/graphics_aidl/` (commit
`b11ead8` of the fork, 180 files, unchanged; origin in
`modules/exynos990/README.md`). Building and installing it through the build were not yet
integrated.

## Radio: use the HyperOS HAL? (14/11/2026)

The user asked whether the HyperOS `IRadio` could replace Samsung's.
**It cannot**:

- The nezha radio is Qualcomm's `qcrilNrd` (`vendor/bin/hw/qcrilNrd`, services
  `vendor.qcrild` 1 to 3), with the AIDL interfaces `android.hardware.radio.*`. It
  depends on `libqcrilNr.so`, `qcrild_libqcrilnr.so` and `qtiwakelock.so`, which speak
  QMI to the Qualcomm modem. The S20+ has a Shannon (Samsung) modem: there is no QMI and no
  compatible modem driver.
- The radio HAL is the bridge between the framework and the modem, so it lives on the
  vendor side and must come from the modem manufacturer: Samsung's `IRadio@1.4`, `IRadioConfig@1.1`
  and `ISehRadio@2.2`.

What matters on the HyperOS side is the **client**, and it accepts the Samsung HAL:

- HyperOS 17's `telephony-common`/`framework.jar` still have the HIDL classes
  `android.hardware.radio.V1_0` to `V1_6` and `radio.config.V1_0/1_1/1_3`, plus
  `RadioServiceProxy`, which picks AIDL or HIDL depending on what the vendor registers.
- The framework matrix only lists HIDL radio at level 7 (`IRadio` 1.6,
  `IRadioConfig` 1.1/1.3). The vendor declares level 4 and 1.4, a divergence that is already
  among the FCM pending items (previous section). At run time, the
  `hwservicemanager` validates against the vendor manifest, not against the framework
  matrix.
- Expected limitation with 1.4: radio features added in 1.5/1.6 and
  in AIDL (5G SA/NR details, network slicing, some signal indicators)
  are unavailable or reduced. Not verified on the device.

An AIDL→HIDL translation layer is not needed as long as the framework keeps
the HIDL client.
