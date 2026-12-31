# HyOS990 face HAL (AIDL) — design (27/12/2026)

Owner's decision (27/12/2026): replace the Samsung HIDL face service and the `services.jar` changes it needs with our
own AIDL face HAL, so the HyperOS framework drives face unlock the way it drives Xiaomi's (`IFace/default`, like
`mifaced` on the donors). The state before this (Samsung HIDL service plus framework edits) is in `docs/face-unlock.md`.

## What goes away

Framework (`port/system/Samsung face unlock in the framework`, all of it; deleted on 28/12/2026):
- `AuthService$Injector.getFingerprintConfiguration` keeping only modality 2: the face entry in
  `config_biometric_sensors` is gone (AIDL HALs are found through their VINTF declaration), so the HIDL fingerprint
  instance that entry dragged in is never created;
- the HIDL adapter edits (unknown features in `enroll`, the empty token in `onAuthenticated`, the skipped
  `revokeChallenge`);
- `HyosSehFace` (Samsung callback registration, the preview drawn with a Java Canvas, Xiaomi code 19, the progress
  gate): the HAL takes the preview surface HyperOS passes to `ISession.enroll` and speaks HyperOS's codes itself.

Vendor: `vendor.samsung.hardware.biometrics.face@2.0-service`, its rc, its HIDL VINTF fragment and its hwservice
context; the face entry of `config_biometric_sensors` in `Panel calibration`/`Stock display calibration`.

## What stays

The Samsung engine and everything below it: `libFaceService.so` (camera client, TA control, storage), `libsecfr_engine.so`,
`libsecfr_model.so` (with the device name patch), `libcamera2ndk_vendor.so` and the camera service HIDL libraries,
`libsecfr_foundation.so` (the Android 12/13 `libstagefright_foundation` `libFaceService` links), the SEC_FR TA, the
secure camera (rebuilt LineageOS provider on the 9611, secure provider on the 990) and the `hal_face_default` grants.

## How `libFaceService` is driven

The Samsung service is a thin HIDL wrapper: it `dlopen`s `libFaceService.so` and takes `android::FaceService::getPointer`
(creates the singleton, 192 bytes, and runs `FaceService::init`). Every operation is an exported `android::FaceService`
method (`setNotifyCallback`, `setActiveUser(uint32, const char*)`, `generateChallenge(uint32, uint64&)`,
`enroll(const hw_auth_token_t*, uint32, std::vector<Feature>&)`, `authenticate(uint64, uint32, const std::vector<uint8_t>&)`,
`cancel`, `enumerate`, `remove(uint32)`, `resetLockout(const hw_auth_token_t*)`, `revokeChallenge`,
`getAuthenticatorId(uint64&)`, `getFeature`/`setFeature`, `setOrientation`, `userActivity`), and results come back through
the HIDL callback it is given. The HAL links `libFaceService.so` and calls those methods on the singleton in process (no
hwbinder, no HIDL service registration).

Callback: `vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFaceClientCallback` (extends
`android.hardware.biometrics.face@1.0::IBiometricsFaceClientCallback`; only this callback type makes the engine build
preview frames). Its signatures, read from the vendor `vendor.samsung.hardware.biometrics.face@2.0.so`:
- `sehOnPreviewUpdated(vec<uint8_t> data, int32_t width, int32_t height, int32_t format, uint32_t orientation)`
- `oneway sehOnAuthenticated(uint64_t deviceId, uint32_t faceId, int32_t userId, vec<uint8_t> token, vec<uint8_t> extra)`
- `sehOnPreviewFrame(memory data, int32_t width, int32_t height, int32_t format, uint32_t orientation)`

A reconstructed `.hal` (same order, so the same C++ vtable) gives the headers; the class itself comes from the vendor
library, as `libFaceService` uses it.

## AIDL side

`android.hardware.biometrics.face-service.hyos`, `IFace/default`, AIDL V4 (nezha's version; amethyst's `mifaced` is
V3 and the framework takes both). Sensor 1: one RGB sensor, strength WEAK (Samsung's face unlock was weak), one
enrollment per user, `halControlsPreview` true. Session mapping:

| `ISession` | `FaceService` / callback |
|---|---|
| `generateChallenge` / `revokeChallenge` | same; `onChallengeGenerated` / `onChallengeRevoked` |
| `enroll`, `enrollWithContext`, `enrollWithOptions` | `enroll(hat, 75, features)` (AIDL features turned into the HIDL ones); preview frames written to the `surfacePreview` of `enrollWithOptions`; Xiaomi acquired code 19 as ring steps (below); `onEnrollmentProgress` only with nothing remaining (HyperOS takes any progress as the end) |
| `authenticate(opId)` | `authenticate(opId, 2, {})`; `onAuthenticationSucceeded` with the HAL token, or a zero token for operation 0; the engine's "no match" (faceId 0) becomes `onAuthenticationFailed` |
| `enumerateEnrollments` / `removeEnrollments` | `enumerate` (face id 0 dropped) / `remove` per id |
| `getFeatures` / `setFeature` | none reported / acknowledged without a call |
| `getAuthenticatorId`, `resetLockout`, `close` | same; `close` cancels and clears the callback |
| `detectInteraction`, `invalidateAuthenticatorId` | not supported / the same id (a weak sensor binds no keys) |

`createSession(sensorId, userId)` creates `/data/vendor_de/<user>/facedata` and runs `setActiveUser(userId, <that path>)`.
Acquired codes: the engine's HIDL `FaceAcquiredInfo` plus one is the AIDL `AcquiredInfo`; vendor codes pass unchanged,
except: INSUFFICIENT while authenticating (the engine's "no match in this frame") is not passed on, vendor 1015 (the
engine's TOO_DARK while authenticating) becomes TOO_DARK, and while enrolling INSUFFICIENT reaches HyperOS only after
2 s without a result or another hint (the engine sends it in short runs while it settles on a frame). The engine's
face positions already follow HyperOS Settings (1009 TOO_LEFT "move to the right", 1011 TOO_RIGHT "move to the left",
1013 TOO_LOW "lower your phone a bit", 1007 TOO_HIGH "raise your phone a bit"; left, right and down checked on
the device); the vendor
codes HyperOS does not know (1006/1008/1010/1012/1014 near the frame edge, 1005, 1017) show its "keep your face inside
the frame".

Enrollment ring: HyperOS Settings draws it in `FACE_INPUT_MULTI_STEP` segments (5, or 9 when
`persist.vendor.miface.info.enroll_version` is not 1), one per vendor code 19 (the first also ends the "face
detected" animation), and the enrollment progress fills the rest and shows the success screen. The HAL sends the
first step with the first result and one more at each quarter of the engine's progress (0, 25, 50, 75 %), the last
with the end.

Preview: HyperOS's framework (`FaceEnrollClient`, `supportsFaceEnrollOptions`) calls `enrollWithOptions` with the
Settings `SurfaceView` as `FaceEnrollOptions.surfacePreview` (`android.view.Surface`, an `ANativeWindow` in the NDK
backend; the older `nativeHandlePreview` HIDL token path is not used). On the first frame the HAL sets the buffer
geometry (640x480 RGBA_8888) and transform (`FLIP_H | ROT_90` for orientation 270, the mirror the Java bridge drew;
`debug.hyos.face_preview.transform` overrides it), then converts each NV21 frame the TA makes (BT.601) into a locked
buffer and posts it. The engine calls `sehOnPreviewFrame` synchronously: on the M21s a frame costs 7 ms on average
(16 ms at most) of its 40–60 ms period.

## Steps

1. Build (done): `scripts/face_hal_build.sh`, catalog group `face-hal` (NDK r25c, the build-tools 37 AIDL compiler
   `android-aidl37` for `android.view.Surface`, frozen face V4/common V4/keymaster V4/hardware.common V2 AIDL, the
   frameworks/native binder NDK headers); `hidl-gen` C++ headers for hidl.base/manager/memory, face@1.0 and the
   reconstructed Samsung callback; links the vendor `libFaceService.so` and the Samsung interface library.
2. HAL code (done): `modules/exynos990/face/hal` (service, `Engine`, `Face`, `Session`, `Preview`).
3. Port, M21s (done): `devices/f41/port/vendor/Samsung face unlock` with `FACE_UNLOCK=hyos` installs the HAL instead of
   the Samsung service (VINTF AIDL fragment, rc in `hal_face_default`); no framework module, no face sensor entry.
4. Tests (done): the M21s and the S20+ (below). `port/system/Samsung face unlock in the framework`, the face sensor
   entries of the `samsung` value and the value itself were deleted on 28/12/2026.

## M21s test (27/12/2026)

Image of `8685784` (local build, OrangeFox). Boot in about 2 minutes, enforcing; `vendor.face-hyos` runs in
`hal_face_default`, registers `IFace/default`, and BiometricService lists sensor 1 (modality 8) with no HAL death. The
engine loads in the HAL process: TEEGRIS SEC_FR TA 2.1.1.3 opened, security level 2, secure camera 4 found.

- The framework keeps the AIDL enrollments in its own list (`settings_face_1.xml`, not the HIDL `settings_face.xml`), so
  at the first boot its cleanup removed the face enrolled through the HIDL service (`FaceInternalCleanupClient` →
  `remove(1)`): moving a phone from the HIDL service to this HAL means enrolling again.
- Enrollment stored the face; unlock from the lock screen worked (3 accepted). The 5 rejections counted are the
  engine's "no match in 5 frames" reports, which it sends while it keeps trying, as with the HIDL service.
- The preview froze after the first frame: the second `dequeueBuffer` came back `BR_FAILED_REPLY` (`EPERM`). The reply
  carries the release fence of the previous buffer, which SurfaceFlinger or the composer created, and
  `hal_face_default` could not use those fds. The denial itself was lost: the kernel audit is limited to 5 messages a
  second (`audit_lost` over 1200 a few minutes after boot). With `fd use` of `surfaceflinger` and
  `hal_graphics_composer_default` allowed live (`ksud sepolicy patch`), the preview ran (335 frames in 21 s, no failure)
  and the enrollment ended; both rules are now in the module's `apply.sh` (policy compiled with `secilc`).
- With one face stored, HyperOS Settings can still open the enrollment; the framework refuses it before the HAL
  ("Reached enrollment limit", no camera). The owner deleted the face and enrolled again.
- Hints during enrollment come from the engine's per-frame status, converted by `FaceRecognizer::convertAcquireEvent`
  in `libFaceService.so`: 2 → NOT_DETECTED, 3 → INSUFFICIENT (HyperOS shows "can't see the face clearly"), 4 → vendor
  1005, 5 → TOO_CLOSE, 6 → TOO_FAR, 8 → TOO_DARK (vendor 1015 in one engine mode), 12 → POOR_GAZE, 14 → vendor 1017;
  status 7 becomes a position code 1006–1014 in the engine first (`to event`, `newRange`), of which 1007 → TOO_HIGH,
  1009 → TOO_LEFT, 1011 → TOO_RIGHT, 1013 → TOO_LOW and 1006/1008/1010/1012/1014 stay vendor codes HyperOS does not
  know (likely the corners and the centre of a 3x3 grid). The first enrollment of the day went from status 7 to 0 in
  5.5 s; the second, with the owner moving, gave 97 frames of status 7 (82 as vendor 1012) and 35 of status 3 over
  21 s. The HAL does not touch the images (the engine reads the secure camera in the TA; the preview is the TA's copy).
- Position test (owner moving the face around the preview): left gave 1009, right 1011, down 1013, each followed by
  1012/1014 as the face left the frame and NOT_DETECTED; HyperOS Settings showed the right directions
  (`convertAndroidFaceCodeToMiFaceCode` and `updateFaceHelpInfo` in its `NewMultiFaceEnrollFragment`). Status 3
  came in runs of 7–10 frames just before the engine took a sample, so Settings kept showing "couldn't see your face
  clearly"; with the 2 s rule it no longer did, and the lock screen no longer showed it during unlock (owner tests).
- The ring only filled at the end (one progress, at the end); with the steps above it fills during the enrollment
  (owner test).
- All of it validated in the Actions image of `71d655a` (run 52181058331): unlock, enrollment with a moving preview,
  the ring and no INSUFFICIENT phrase (owner test).
- Harmless: the HyperOS system libraries in the HAL process read `persist.sys.*` and `vendor.display.*`/`vendor.gpp.*`
  properties and look up `vendor.perfservice` (denied, defaults used); libbinder warns that the thread pool was not
  started before `addService`.

## S20+ (27/12/2026, tested on 28/12/2026)

`devices/y2s/device.conf` has `FACE_UNLOCK=hyos` (y2slte inherits it): `devices/y2s/port/vendor/Samsung face unlock`
installs the engine of blobs/y2s (G986BXXSNHYB1) as before (libsecfr_foundation, the `ro.vendor.hyos.face_dev`
patch of libsecfr_model for the RGB + 2PD configuration, the secure camera provider of `modules/exynos990/seccam`) and
this HAL instead of the stock HIDL service; its SELinux gets the preview rules of the M21s (system/platform app
binder and fds, the SurfaceFlinger and composer fences) and loses the `ISehBiometricsFace` hwservice context. The
S20+ `libFaceService.so` exports the same `android::FaceService` API as the F415F one (127 symbols; only the internal
`sendTemplate` differs) and its interface library the same 70 callback symbols; the HAL built against the S20+
libraries with every symbol resolved, and the module's `apply.sh` ran on a copy of the LineageOS vendor policy
(compiled with `secilc`). The S20+ keeps a face enrolled through the HIDL service in the HIDL list, so the first
boot removes it: enroll again.

Tested on 28/12/2026 in the Actions image of `5938159` (run 52193131423, `HyOS990_S20Plus_20261228.zip`, installed
by the owner through OrangeFox): the owner reported everything working, enrollment with the live preview, the ring
and unlock, so the RGB + 2PD frames reach the engine through the HAL as with the HIDL service. With both devices on
the HAL, the HIDL path was deleted the same day (the `services.jar` module, the `config_biometric_sensors` face
entries of `Stock display calibration` and `Panel calibration`, and the `samsung` value of `FACE_UNLOCK`).

## Logging

The Samsung engine logs every frame at INFO under the `sec_fr_*` tags: on 30/12/2026 a scan on the S20+ produced
about 585 lines a second from the HAL process, which pushed everything else out of logcat within minutes. Both
face modules set `log.tag.sec_fr_engine_teegris`, `sec_fr_AImageClient`, `sec_fr_FaceRecognizer`,
`sec_fr_FaceCameraClient` and `sec_fr_FaceWorkerManager` to `W` (warnings and errors kept). Tested live on the S20+
with `setprop`: the unlock was unchanged and a 2.4 s scan left 168 lines, mostly session setup. Since 31/12/2026
`log.tag.FaceServiceCallback=W` too: that per-frame line ("sendOnAcquired vendorCode=11") is `libFaceService`'s own
tag, not ours. The SEC_FR trusted app printed about 30 lines per camera frame into the kernel log through the
TEEGRIS log forwarding; the S20+ kernel rate limits them (patch `0036` of `patches/kernel/lineage`, 40 lines every
5 s, then a "tzdev sec_fr log: N callbacks suppressed" line). Tested on a one-boot test kernel: six unlocks of
0.6 to 1.4 s with about 170 lines each, all session setup. The M21s kernel (`tz_iwlog.c`) is not changed. See
`docs/field-check-20261230.md`.
