# HyOS990 fingerprint HAL (HyperOS on the Samsung QBT2000)

Source: `modules/exynos990/fingerprint/`, built by `scripts/fingerprint_hal_build.sh` (group
`fingerprint-hal` of `scripts/dependencies.sh`), installed by the `fingerprint/` part of
`platforms/exynos990/port/vendor/LineageOS`. Started on 02/12/2026; **tested on the device on 02/12/2026**: enrollment, unlock and the touch animation work.

## Why

- On the LineageOS 24.0 vendor base the fingerprint runs on the LineageOS Samsung AIDL HAL
  (`android.hardware.biometrics.fingerprint-service.samsung`, `libbauthserver.so`). Unlock with
  enrolled prints works; enrolling new prints fails (user report, 02/12/2026, "for some time").
- The y2s vendor does not set `ro.vendor.fingerprint.request_touch_event` (device check of
  29/11/2026): the ultrasonic sensor detects the finger itself (qbt2000 `fd_gpio` interrupt), so the
  touch notice (`request(22, 2/1)`) is not the missing piece. The `HyosFodTouch` bridge of
  `services.jar` still called the old HIDL `ISehBiometricsFingerprint@3.0`, which no longer exists
  (`NoSuchElementException` in every log since 27/11).
- HyperOS takes the finger state from the HAL as `onAcquired(VENDOR, 22)` (finger down) and
  `onAcquired(VENDOR, 23)` (finger up) (`FingerprintServiceStubImpl.isFingerDownAcquireCode` /
  `isFingerUpAcquireCode`, `miui-services.jar`), the Xiaomi HAL convention. The Samsung library
  reports them as capture events (`SEM_FINGERPRINT_EVENT_CAPTURE_STARTED` 10002,
  `FINGER_LEAVE` 10004, `FINGER_LEAVE_TIMEOUT` 10007), which the LineageOS HAL kept to itself.
- The nezha serves `vendor.xiaomi.hardware.fingerprintextension.IXiaomiFingerprint/default` next
  to `IFingerprint` (mfp-daemon); HyperOS calls `extCmd(20, networkType)` on it and the framework
  compatibility matrix lists it.

## What the HAL does (on top of the LineageOS HAL, Apache-2.0, commit c2813c53)

- Finger events: 10002 → `onAcquired(VENDOR, 22)`, 10004/10007 → `onAcquired(VENDOR, 23)`, once
  per change, reset at each enrollment/authentication; off with
  `ro.vendor.fingerprint.xiaomi_finger_events=false`.
- `IXiaomiFingerprint` V1 (`aidl/`, reconstructed from the HyperOS client stub: one method,
  transaction 1, hash `1ed45089…`), registered next to `IFingerprint`; every `extCmd` is logged and
  answered 0.
- sec_ts reader mode before each enrollment and authentication (`fod_enable,1,1,0`,
  `set_fod_rect,<ro.vendor.fingerprint.tsp_fod_rect>`, `set_temperature,1`), the One UI
  `SemUdfpsTspManager` commands `HyosFodTouch` used to send; the rectangle comes from
  `FOD_SENSOR_RECT` of `device.conf` (`vendor/Samsung fingerprint on HyperOS`).
- Logs every message of the Samsung library (`legacy: error|acquired|enrolling …`) for the
  enrollment diagnosis.
- `fingerprint.sysprop` (Soong `sysprop_library`) replaced by `FingerprintHalProperties.h`
  (`__system_property_get`, same property names).

## Build and install

NDK r25c, API 33, frozen AIDL headers only (fingerprint V4, biometrics.common V4, keymaster V4 from
LineageOS hardware/interfaces a0221f11); the vendor NDK libraries are linked. The symbol audit
checks libbase/AIDL/binder/log symbols against the port vendor/system. SELinux (vendor CIL):
`hyos_fingerprint_ext_service` (added by `hal_fingerprint_default`, found by system_server and
system_app), sec_ts `cmd` write and node reads for `hal_fingerprint_default`.
`HyosFodTouch` was removed from `system/Samsung SehLights compatibility` (and the `smali`
subcommand from `scripts/fingerprint_seh.sh`); `HyosTouchPower` (double tap, AOD) stays.

## Device test (02/12/2026, passed)

Installed with the 0.2.5 incremental OTA. Enrollment of a new finger completed, unlock with the
enrolled fingers works (screen off and AOD), and the HyperOS touch animation on the sensor now plays.
The log (`out/logs/fphal-test-20261202/logcat.txt`) shows the whole chain: `finger down ->
onAcquired(VENDOR, 22)` and `finger up -> onAcquired(VENDOR, 23)` from the HAL, translated by HyperOS
to its acquired codes 100/101 (`FingerprintManager: onAcquired: 100, 0`), and
`IXiaomiFingerprint.extCmd(18, 1)` calls; no SELinux denial for the HAL or the touchscreen node. This
confirms the cause of the enrollment failure: HyperOS waits for the Xiaomi finger events, which the
LineageOS HAL kept to itself. The checks used:

1. `logcat | grep -E "fingerprint-service|legacy:|onAcquired\(VENDOR|IXiaomiFingerprint"` while
   enrolling; check `service list | grep fingerprintextension`.
2. Enrollment from Settings, unlock, AOD unlock.
3. If enrollment still fails, the `legacy:` lines show the Samsung error and acquired codes.

## Enrolling another fingerprint (04/12/2026)

- Symptom: after the first fingerprint, every new enrollment closed at once ("could not, try
  again"). The trustlet refused the first capture: `do_enroll_stub failed : 48`, HAL
  `legacy: error 1001`, before any touch.
- Cause: the ultrasonic sensor keeps background calibrations (CBGE, `/data/vendor/biometrics/meta`)
  per sensor temperature, and the trustlet refuses an enrollment when none is near the current
  temperature (authentication still works). One UI creates them; nothing in our HAL asked for them,
  so after 30/11 only 3 bins remained (28.5, 33.4, 36.2 C) and enrollments at 30 C failed.
- Fix:
  - `ro.vendor.fingerprint.force_calibrate=true` (module `vendor/Samsung fingerprint on HyperOS`)
    turns on the LineageOS forced calibration (SEM request 21) at enroll.
  - `Session::generateChallenge` also asks for it, a few seconds before enroll, because the new bin
    is saved about 1.5 s after the request: without it the first attempt at a new temperature
    still failed.
  - `translate()` (`Legacy2Aidl.h`) now zeroes the legacy token and sets
    `HW_AUTH_TOKEN_VERSION`; the version byte was uninitialized. Not the cause of this failure,
    but the token goes to the trustlet.
- `deleteCBGE Fail : -1` lines after each calibration are noise of the Samsung library.
- Device test: a forced calibration created bin 3 (30.26 C) and the next enrollment at 30.25 C
  passed (second fingerprint, `fid=2`); with the final HAL live, both fingerprints unlock and an
  enrollment starts without error 48. Logs in `out/logs/fp-enroll-20261204/`.
