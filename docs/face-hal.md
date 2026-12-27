# HyOS990 face HAL (AIDL) — design (28/12/2026)

Owner's decision (28/12/2026): replace the Samsung HIDL face service and the `services.jar` changes it needs with our
own AIDL face HAL, so the HyperOS framework drives face unlock the way it drives Xiaomi's (`IFace/default`, like
`mifaced` on the donors). The state before this (Samsung HIDL service plus framework edits) is in `docs/face-unlock.md`.

## What goes away

Framework (`port/system/Samsung face unlock in the framework`, all of it):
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

`android.hardware.biometrics.face-service.hyos`, `IFace/default`, AIDL version of the donors' framework (V3 on amethyst,
V4 on nezha; the framework takes both). Sensor: one RGB sensor, strength WEAK (Samsung's face unlock was weak),
`halControlsPreview` true. Session mapping:

| `ISession` | `FaceService` / callback |
|---|---|
| `generateChallenge` / `revokeChallenge` | same; `onChallengeGenerated` / `onChallengeRevoked` |
| `enroll(hat, type, features, previewSurface)` | `enroll(hat, 75, features)`; preview frames written to the surface; Xiaomi acquired code 19 at the first face in frame; `onEnrollmentProgress` only with nothing remaining (HyperOS takes any progress as the end) |
| `authenticate(opId)` | `authenticate(opId, 0, {})`; `onAuthenticationSucceeded` with the HAL token, or a zero token for operation 0 |
| `enumerateEnrollments` / `removeEnrollments` | `enumerate` / `remove` per id |
| `getFeatures` / `setFeature` | `getFeature` / `setFeature` |
| `getAuthenticatorId`, `resetLockout`, `close` | same; `close` cancels and clears the callback |
| `detectInteraction`, `invalidateAuthenticatorId` | not supported / new random id |

`createSession(sensorId, userId)` runs `setActiveUser(userId, /data/vendor_de/<user>/facedata)`.

Preview: the framework turns the `Surface` into a native handle holding a HIDL token of a bufferqueue@1.0
`IGraphicBufferProducer` (`SurfaceToNativeHandleConverter` in `libandroid_servers`: `B2HGraphicBufferProducer`,
`createHalToken`). The HAL gets the producer back through `android.hidl.token@1.0::ITokenManager`, dequeues RGBA
buffers, imports them with `AHardwareBuffer_createFromHandle`, writes the NV21 frames the TA makes (640x480,
orientation 270) and queues them with the buffer transform (rotation and mirror), the way `mifaced` lets the camera
service fill that surface.

## Steps

1. Build: `scripts/face_hal_build.sh`, NDK and AIDL compiler as the fingerprint HAL; frozen face/common/keymaster/common
   AIDL; `hidl-gen` C++ headers for face@1.0, the reconstructed Samsung callback, bufferqueue@1.0, token@1.0 and
   memory@1.0; links the vendor `libFaceService.so` and the Samsung interface library.
2. HAL code (`modules/samsung/face`): service, `Face`, `Session`, callback bridge, preview writer.
3. Port: the vendor module installs the HAL instead of the Samsung service (VINTF AIDL fragment, rc in
   `hal_face_default`, `hal_face_service` binder context); the framework module and the face sensor entry go.
4. Tests on the M21s, then the S20+ (2PD configuration through the same engine).
