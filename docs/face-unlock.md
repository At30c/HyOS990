# Face unlock on the Exynos 990 (research and draft, 24/12/2026)

> Superseded: since 27/12/2026 face unlock runs on the HyOS990 AIDL face HAL (`docs/face-hal.md`), tested on the M21s
> and the S20+. The HIDL path this file describes (the `FACE_UNLOCK=samsung` value, the `config_biometric_sensors`
> face entry and `port/system/Samsung face unlock in the framework`) was deleted on 28/12/2026; the file stays as the
> research record.

Owner's request (24/12/2026): face unlock through the hardware, researched and drafted, tested on the M21s during the
owner's work hours. Nothing is built yet.

## What HyperOS expects

- The donor (nezha, Qualcomm) declares one AIDL HAL in its ODM, `android.hardware.biometrics.face` version 4,
  `IFace/default` (`odm/etc/vintf/manifest/android.hardware.biometrics.face-v4.xml`), served by Xiaomi's
  `odm/bin/hw/mifaced` (`odm/etc/init/miface.rc`, data in `/data/vendor/face`) with `libmiface.so`.
- The matching runs in MiTEE (Xiaomi's TEE over the Qualcomm one; `miface_start_wait_mitee_boot_completed.rc`) and partly
  on the Hexagon DSP (`libfacesr_unit_test_hexagon_skel.so`). None of it can run on an Exynos.
- Settings (`system_ext/priv-app/Settings`) and SystemUI use the standard face API, so any `IFace/default` V4 HAL is
  enough on the framework side, plus:
  - the face sensor in `config_biometric_sensors` (today only the fingerprint, `0:2:15`): `<id>:8:<strength>`, modality 8
    (face), strength 255 (weak) or 15 (strong);
  - the `android.hardware.biometrics.face` feature (`vendor/etc/permissions/android.hardware.biometrics.face.xml` on
    the donor).
- On the S20+ today: no face service at all (`dumpsys face` empty, no face HAL, no face feature), `dumpsys biometric` lists
  only sensor 0 (fingerprint).

## The Samsung hardware path

The stock S20+ firmware has Samsung's own secure face recognition. From the stock dumps of
`gitlab.com/Android-Dumps/samsung` (read only: y2s G986BXXSDEVB1, Android 12; r8s G780FXXUBFWD2, Android 13):

| Piece | Stock path | On the S20+ (LineageOS 19/12 vendor) |
|---|---|---|
| TEEGRIS trusted app "SEC_FR" (secure face recognition, ~8.9 MB) | `vendor/tee/00000000-0000-0000-0000-5345435f4652` | present (SHA-1 `9713a451…`, 8,945,133 bytes) |
| Secure camera in the kernel (front sensor frames into protected memory, `SMC_SECCAM_*`) | `CONFIG_SECURE_CAMERA_USE`, `SECURE_CAMERA_FACE` in `is-v8_1_0/is-config.h` | `CONFIG_SECURE_CAMERA_USE=y`; `SECURE_CAMERA_FACE` to check in the LineageOS kernel source |
| Samsung face HAL (HIDL) | `vendor/bin/hw/vendor.samsung.hardware.biometrics.face@2.0-service`, its `.rc`, `vendor/lib64/libFaceService.so`, `vendor.samsung.hardware.biometrics.face@2.0.so` | missing |
| Android 13 stock: a face APEX | `vendor/apex/com.samsung.android.biometrics.face.signed.apex` (r8s) | missing |
| Samsung framework side | `system/priv-app/FaceService/FaceService.apk` (Samsung's own enrolment and service) | not usable on HyperOS |

The TA on the phone does not match either dump: r8s FWD2 has SHA-1 `63c066ec…`, y2s DEVB1 another size (8,949,229
bytes). The LineageOS vendor takes its blobs from the S20 FE `G780FXXSNFYH1`, so the Samsung HAL should come from that
same firmware (or ship with its own TA from one firmware), so the HAL and the TA speak the same protocol version.

## The Samsung face HAL (read from the S20 FE G780FXXUBFWD2 dump, 24/12/2026)

Copies for analysis only in `out/analysis/face/r8s-G780FXXUBFWD2/` (service SHA-1 `4a859115…`, `libFaceService.so`
`b461277f…`, as listed in the dump's `all_files.sha1`).

- `vendor.samsung.hardware.biometrics.face@2.0-service` (`.rc`: `class late_start`, `user system`, `group system input
  uhid`) links `android.hardware.biometrics.face@1.0` and `vendor.samsung.hardware.biometrics.face@2.0`.
  `ISehBiometricsFace` extends the standard HIDL `IBiometricsFace@1.0` (`setCallback`, `generateChallenge`, `enroll`,
  `revokeChallenge`, `getFeature`, `getAuthenticatorId`, `cancel`, `enumerate`, `remove`, `authenticate`,
  `resetLockout`) and adds `sehSetCallback`, `sehAuthenticate`, `sehConfigurePreview`, `sehSetRotation`,
  `sehPauseEnrollment`/`sehResumeEnrollment`, `sehOpenTaSession`/`sehCloseTaSession`/`sehIsTaSessionClosed`,
  `sehGetTaInfo`, `sehGetEngineVersion`, `sehGet/SetSecurityLevel`, `sehGet/SetFaceTag(List)`, `sehGetServicePid` and a
  TA download path (`sehPrepareTaInstallation`, `sehInstallTaDataChunk`, `sehFinishTaInstallation`; strings
  `DownloadableTAUtil`, `//FACE_TA_VERSION:`). Its client callback adds `sehOnAuthenticated`, `sehOnPreviewFrame`,
  `sehOnPreviewUpdated`.
- `libFaceService.so` opens the front camera itself through the vendor camera NDK (`libcamera2ndk_vendor`:
  `ACameraManager_openCamera`, capture session with session parameters, repeating request) and handles secure and normal
  buffers ("Because buffer is secure buffer…"), with the recognition in `libsecfr_engine.so` and `libsecfr_model.so`
  (more vendor libraries to bring) and `libstagefright_foundation`/`libmediandk`.
- Consequences:
  - The framework still drives HIDL `IBiometricsFace@1.0` HALs when `config_biometric_sensors` lists them (as it did
    for the Samsung HIDL fingerprint before our AIDL HAL), so a first test can run the Samsung service as it is, with
    only the sensor entry (`1:8:255`), the feature XML and SELinux. A HyOS990 AIDL V4 bridge (preview surface,
    `sehConfigurePreview`) comes after, if the HIDL path is not enough for HyperOS Settings.
  - The TA comes with the APEX: `libFaceService` reads `/apex/com.samsung.android.biometrics.face/etc/ta/faceta` and
    `.../ta/bta` (Android 13 stock: `vendor/apex/com.samsung.android.biometrics.face.signed.apex`), next to the preloaded
    `/vendor/tee` one. Taking the APEX, the service and the libraries from one firmware keeps the TA and the HAL at the
    same version, whatever TA the LineageOS vendor has.
  - Camera choice: `selectCameraId` walks the camera list and keeps the camera whose characteristics carry Samsung vendor
    tags (`sec_fr_CameraSearchTag`, `selectCameraID_ByOptionTag`, `FaceVendorTag`), then sets Samsung request tags
    (`setCaptureRequestTag`, FPS, brightness) on its session. The tag names are in the binary's data; to be read next.
  - The camera: on the S20+ the camera service is fed by the MIVI adapter (`vendor/Xiaomi MIVI camera`), which exposes
    the Xiaomi-style cameras, not the Samsung provider's. The face service asks the camera service for a front camera
    and a secure stream; the adapter has to pass that through to the Samsung HAL (or the face service has to reach the
    Samsung provider). To check how it picks the camera id and the secure stream (vendor tags, session parameters).

## Draft of the HyOS990 side

1. **Blobs.** A Samsung blob source for the HAL files (service, `libFaceService.so`, the HIDL interface library, the
   `.rc`, the APEX if the HAL needs it) from the firmware of the vendor's TA. The Samsung firmware left the build on
   29/11, so this is a small recipe like `blobs/` (files and SHA-256 only, never committed).
2. **Bridge HAL.** `android.hardware.biometrics.face-service.hyos` (AIDL V4, `IFace/default`), like the fingerprint HAL
   (`modules/exynos990/fingerprint`): `getSensorProps` (one sensor, `FaceSensorType::RGB`, strength weak), `createSession`
   → `ISession` (`generateChallenge`, `enroll`, `authenticate`, `detectInteraction`, `enumerateEnrollments`,
   `removeEnrollments`, `getAuthenticatorId`, `resetLockout`), translated to the Samsung `ISehBiometricsFace` calls, with
   the Samsung callbacks mapped to `ISessionCallback` (acquired info, enrollment progress, authenticated, errors).
3. **Reverse engineering** (the long part): the `ISehBiometricsFace` methods and how `libFaceService` gets the camera
   frames: whether it opens the front camera itself in secure mode through the Samsung camera HAL, or expects the
   framework to send a preview surface (`sehRequest`). Read from the stock service, `libFaceService.so` and
   `FaceService.apk` (what Samsung's framework calls).
4. **Platform pieces.** The face feature XML, `config_biometric_sensors` with the face sensor, SELinux for the HAL domain
   (TEEGRIS device, camera, `/data/vendor/face`), and the kernel check of `SECURE_CAMERA_FACE`.
5. **Strength.** Samsung's own face recognition was a weak biometric (screen unlock, not payments); the same here.

## Engine, TEE and camera service (24/12/2026)

- `libsecfr_engine.so` (needs `libteecl.so`, the TEEGRIS client the fingerprint HAL also uses, and `libsecfr_model.so`)
  opens the TA with `TEEC_InitializeContext`/`TEECS_OpenSession`, from the APEX (`.../etc/ta/faceta`) or the preloaded
  `/vendor/tee/00000000-0000-0000-0000-5345435f4652` (`SEC_FR_TEEGRIS_TL_UUID`), and uses `/dev/s5p-smem`, the secure camera
  memory (present on the M21s: `crw-rw---- system system 10,93`).
- `libcamera2ndk_vendor.so` (Android 13) reaches the camera service through the HIDL
  `android.frameworks.cameraservice.service@2.0/2.1`; the HyperOS cameraserver still serves @2.0, @2.1 and @2.2 (and the
  AIDL one), so no camera service adapter is needed on that side.
- Libraries the HAL needs that neither the LineageOS vendors nor HyperOS carry: `libcamera2ndk_vendor.so`,
  `android.hardware.biometrics.face@1.0.so` (vendor copy), `android.frameworks.cameraservice.{common,device,service}@2.x`;
  `libmediandk`, `libhidlmemory`, `android.hidl.allocator@1.0` exist only in system (vendor copies needed for a real install).

## M21s

The owner asked to test on the M21s (Exynos 9611) during work hours. Its vendor has the SEC_FR TA too
(`/vendor/tee/00000000-0000-0000-0000-5345435f4652`, 8,315,237 bytes, another build than the S20+'s) and
`CONFIG_SECURE_CAMERA_USE=y`. There is no Exynos 9611 dump on the GitLab mirror, so its own HAL would come from the
SM-F415F firmware.

First run (24/12/2026, owner's approval): the S20 FE service started by hand from `/data/local/tmp/face` as root, with the
missing libraries next to it (nothing installed). Every library resolved (`SehBiometricsFace starts`,
`SehBiometricsFace::SehBiometricsFace`); it stopped at registration: hwservicemanager "Cannot find entry
vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace/default in either framework or device VINTF manifest". The TA
is not opened in the constructor (it opens on enrolment or authentication), so the TEE session and the camera choice are
still untested. Next: a device manifest fragment for `ISehBiometricsFace/default` and `IBiometricsFace/default` (a
module, or a bind mount plus a hwservicemanager restart for a live test), then a client: the framework (face sensor in
`config_biometric_sensors`) or a small HIDL test client calling `setCallback`, `generateChallenge` and `enroll`.

The camera side is there on the M21s: the Samsung camera provider (no MIVI adapter on this platform) has a fifth camera,
`device@1.1/internal/4`, outside the four public ones, with the `SECURE_IMAGE_DATA` capability and
`samsung.android.control.availableFaceLockFpsRange` (`0x8000005f`), and cameraserver lists it as device 4. That is the
camera `libFaceService` looks for by its Samsung tags (the tag names are not plain strings in the library). On the S20+
the MIVI adapter would have to pass the same secure camera through.

## S20+ (24/12/2026, evening)

The owner chose the S20+ for the next step. The stock S20+ 5G vendor of G986BXXSNHYB1 (`out/downloads/samsung-study`, the
last Samsung firmware) has the whole face HAL (service, `.rc`, `libFaceService.so`, `libsecfr_engine.so`,
`libsecfr_model.so`, `vendor.samsung.hardware.biometrics.face@2.0.so`, `libcamera2ndk_vendor.so`), and its SEC_FR TA is
the one on the phone (SHA-1 `9713a451…`, 8,945,133 bytes: the LineageOS vendor carries the same file). Its face APEX
(`com.samsung.android.biometrics.face.signed.apex`) holds only `apex_manifest.pb`: a placeholder for downloadable TA
updates, so the service uses the preloaded `/vendor/tee` TA. That set, with the HIDL interface and cameraservice
libraries of the S20 FE dump, needs nothing else from the phone (every other library is in `/vendor/lib64` or
`/system/lib64`).

Test: the device manifest directory copied to `/data/local/tmp/face/vintf` with a fragment for
`vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace/default` and
`android.hardware.biometrics.face@1.0::IBiometricsFace/default` (`vendor_configs_file`), bind-mounted over
`/vendor/etc/vintf/manifest` in init's mount namespace, `hwservicemanager` restarted (its `onrestart` restarts the HALs
and the main class), then the service started as root from `/data/local/tmp/face`. It registered: `lshal` lists both
interfaces, `Registered vendor.samsung.hardware.biometrics.face@2.0::ISehBiometricsFace/default`. Nothing called it yet
(no face sensor in `config_biometric_sensors`, no client), so the TA session and the camera are still untested.

**Do not restart `hwservicemanager` on a running phone again**: after that restart the owner could not unlock the S20+
with the PIN until a full reboot (which also undid the test; the boot after it unlocked normally). The saved log
(`face-unlock-fail-logcat.txt`, 75k lines) has no init messages, so which service did not come back is not proven; the
likely cause is that the TEEGRIS-backed gatekeeper or keystore does not recover from a HAL restart. The manifest has to
be in place at boot instead: a test vendor image (the 0.4.3 vendor of `out/ota/base/0.4.3` plus the fragment, flashed
from fastbootd and reverted the same way) or the real module.

### Test vendor image (24/12/2026, not flashed yet)

`out/face-vendor/y2slte/build_face_vendor.sh` copies the vendor tree of the port (`out/port/y2slte-lineage`), first packs
it untouched exactly like `scripts/images.sh` (EROFS `lz4hc,9`, `-T 1640995200`, UUID from `hyos990-erofs:vendor`, AVB
signed with the vendor toml of the 19/12 LineageOS extraction) and checks that the result is byte for byte the 0.4.3
vendor (`out/ota/base/0.4.3/vendor.img`, `c0c757d8…`, the same as `vendor_a` on the owner's phone). Then it adds the
VINTF fragment, the service in `bin/hw` and the eleven libraries in `lib64` (contexts inherited: `vendor_configs_file`
for the fragment, `vendor_file` for the rest; no `.rc`, the service is started by hand as root after boot) and packs
`vendor_face.img` (269,824,000 bytes, `567fad73…`, fsck ok). `out/face-vendor/y2slte/flash_vendor.sh IMAGE` flashes
`vendor_a` from fastbootd and checks the block device after the boot; restoring is the same script with the 0.4.3 vendor.
The 0.4.3 vendor has to be back before the next incremental OTA, which checks the source partitions.

### On the phone: TA session works, the camera is the blocker (24/12/2026)

`vendor_face.img` was flashed to `vendor_a` (owner's go-ahead; `flash_vendor.sh`, block device checked `567fad73…`). The
fragment was read at boot (no live restart), the service started by hand as root from `/vendor/bin/hw` and registered
both interfaces, and the owner unlocked with the PIN normally.

Client: `modules/exynos990/face/tests/hyos_face_test.cpp`, a HIDL `android.hardware.biometrics.face@1.0` client
(`enumerate`, `id`, `auth [SECONDS]`), headers from `hidl-gen` over the `biometrics/face/1.0` `.hal` files of the LineageOS
`android_hardware_interfaces` tree of the audio sources, built with the NDK r25c like the audio HAL
(`_LIBCPP_ABI_NAMESPACE=__1`, `-nostdlib++`) against the phone's own 64-bit libraries (see the file header).

`hyos_face_test enumerate` (as root, `LD_LIBRARY_PATH=/vendor/lib64:/system/lib64`): `setCallback` OK, `setActiveUser(0,
/data/vendor_de/0/facedata)` OK, `enumerate` OK with 0 faces. In the service log:

- the SEC_FR TA opened in TEEGRIS (`TA session : 0, version : 13.5.2.4.0`, path `/vendor/tee/…5345435f4652`,
  `startTeegrisApp() succeed` in 94 ms), answered `TEEC_InvokeCommand` (security level 0 → 2, return 0) and closed cleanly
  (`_ShutdownTeegrisApp() succeed`): the TEE side of Samsung's face recognition works on HyOS990;
- the camera search failed: `getCameraIdList` sees 6 cameras (the MIVI adapter's), `[tag=1] add camera 1`, then
  `selectCameraID_ByOptionTag - cannot find usable camera` (-5000) and `setCameraConfiguration is failed`. The service wants
  the Samsung front camera marked by a Samsung option tag (on the M21s: the hidden `internal/4` camera with
  `SECURE_IMAGE_DATA` and `samsung.android.control.availableFaceLockFpsRange`); the adapter does not expose it.

Next: read in `libFaceService.so` which characteristic `selectCameraID_ByOptionTag` checks, then expose the Samsung HAL's
secure front camera through the MIVI adapter (as a system-only camera, so apps do not list it), and run `auth`.
The phone keeps the test vendor until then; the 0.4.3 vendor goes back before any OTA.

### Which camera the face service wants (24/12/2026)

`libFaceService.so` picks its camera in `CameraSearchTag` with tags it resolves by name at run time
(`ACameraManager_getTagFromName`); the names and their internal numbers come from a table built in `libsecfr_model.so`
(its static initializer; `ExynosConfigFactory` is chosen from `ro.soc.model`/`ro.hardware`, both Exynos on HyOS990):
1 `android.lens.facing` (0x80005), 2 `android.request.availableCapabilities` (0xC000C), 3
`android.scaler.availableStreamConfigurations` (0xD000A), 4 `android.sensor.info.activeArraySize` (0xF0000), 101
`samsung.android.control.availableFaceLockFpsRange`, 102 `samsung.android.control.availableFeatures`, 103
`android.sensor.info.exposureTimeRange` and more for the request and result tags. `createSearchTag` uses tags 1 and 3, plus 2
in the secure configuration; `createSearchOptionTag` uses tag 4; `selectCameraID_ByOptionTag` ranks the candidates with it.
`ro.product.vendor.device` is `mivendor` on HyOS990 (`y2s` on stock); the library reads it, effect not checked.

`out/face-client/camera_list` (source `modules/exynos990/face/tests/camera_list.c`) lists every camera of the Samsung HAL3
module without opening any (run as root with `vendor.camera.provider` and `cameraserver` stopped, output through a pipe: the
probe drops to the provider identity, which may not write an inherited file). The module reports 6 cameras and answers
for ids 0-5, 20, 21, 23, 50 and 52. **Camera 5 is the secure face camera**: front facing, orientation 270, capabilities
only `SECURE_IMAGE_DATA` (13), active array 3648x2736 (the front sensor of camera 1), the same YUV/private stream sizes as
camera 1, and `samsung.android.control.availableFaceLockFpsRange` 8 30. Camera 4 is a rear 640x480 depth camera
(capability 8). The services came back after the probe.

A camera whose only capability is `SECURE_IMAGE_DATA` is a hidden secure camera for cameraserver: apps never see it,
vendor clients (the face service through `android.frameworks.cameraservice`) do. The MIVI adapter only hands over the
cameras listed in `hyos_micam.conf`, and its core runs every session through the MIVI pipeline, which cannot touch
protected buffers. Two ways to expose camera 5:
1. A second provider instance in `hyos_micam_service` (which already holds the Samsung module) that serves only camera 5
   straight from the HAL3 module, bypassing the MIVI core: the clean path for secure streaming.
2. List camera 5 in `hyos_micam.conf` like camera 20 and see what the MIVI core does with it: a quick test, likely to fail
   on the protected buffers or to rewrite the capabilities.

### Secure camera provider (24/12/2026, built, not flashed yet)

The owner chose option 1. `modules/exynos990/seccam` (README there) builds `libhyos_secure_camera.so` with
`scripts/seccam_build.sh`: the LineageOS Samsung AIDL camera device classes unchanged, the AOSP camera common
helpers with two small patches (no second `camera_module->init()`; no Gralloc4/HIDL mapper headers and no SMPTE
2094-50 calls, absent from rodin's libui), and our provider, which serves only HAL camera 5 as
`device@1.1/internal/100` on `ICameraProvider/internal/1` (the MIVI provider uses ids 0-5). Sources and frozen
AIDL interfaces are pinned in `scripts/dependencies.sh` (`HYOS_SECCAM_*`, camera group); the vendor
`android.hardware.camera.*-V1-ndk` libraries, rodin's libui and the system LLNDK libraries are linked with
`--no-undefined`. Build fixes on the way: `-include cmath` (libui's Rect.h), `CAMERA_64BIT_USAGE` (the camera3
stream layout of the LineageOS y2s config, as in the camera wrapper), the AOSP `hardware/camera.h` placed next to
the Samsung `camera_common.h`/`camera3.h`, `-fno-rtti`, and the HIDL graphics common headers generated with the
audio host `hidl-gen`.

`hyos_micam_service` now `dlopen`s the library after registering `internal/0` (logs "secure camera provider: N"
or "no secure camera provider"). The second test vendor (`out/face-vendor/y2slte/build_face_vendor2.sh`,
`vendor_face2.img`, 269,979,648 bytes, `d1795937…`) is the first one plus that service, the library, a VINTF
fragment for `ICameraProvider/internal/1` version 1 (`hyos990-seccam.xml`), the interface line in
`hyos990-micam.rc` and `...ICameraProvider/internal/1 u:object_r:hal_camera_service:s0` in
`vendor_service_contexts` (plat only maps `internal/0`).

### Secure camera provider on the phone (24/12/2026)

Test vendors 2 (`d1795937…`, camera id 100) and 3 (`4f19b18a…`, id 10) flashed with the owner's go-ahead, block device
checked each time. `hyos_micam_service` logged `200 Samsung vendor tags in 14 sections`, `serving HAL camera 5 as
device@1.1/internal/10 (facing 1)` and `registered ...ICameraProvider/internal/1`; cameraserver: `Camera provider
...internal/1 ready with 1 camera devices`, while the public camera count stays 6 and the MIVI camera app still lists
`[0, 1, 2, 3, 4, 5]` (the secure camera is hidden from apps). No new crash.

With id 100 the face service saw 7 cameras but skipped it: `CameraSearchTag::skipCameraID` drops ids above 19
(`stoi(id) > 19`). With id 10 (`ExynosConfigFactory: secureRGBConfig`): `[tag=1] add camera 1`, `[tag=1] add camera
10`, `[tag=2] add camera 10`, `[tag=3] add camera 10`, `camera id 10 is usable`.

`hyos_face_test` now has `enroll [SECONDS]` (generateChallenge, then enroll with a token built in the client: the
challenge, an invalid HMAC). `auth` stops at `retrieveSecureUserID is failed` (nothing enrolled); `enroll` reaches
the TA, which refuses the token in `sec_fr_engine_init_enroll` (return -2011) before any camera is opened. A real
enrollment needs a token signed by the gatekeeper, that is the framework flow (PIN confirmation, then the face
enrollment of Settings).

The HyperOS 17 `services.jar` still has the HIDL face path (`sensors/face/hidl/HidlToAidlSensorAdapter`,
`android.hardware.biometrics.face.V1_0.IBiometricsFace`), so the framework can drive the Samsung HIDL service once the
sensor is declared. Next, as a real build: the face HAL in the vendor started by init in its own SELinux domain (TEE,
camera client, `/data/vendor_de/<user>/facedata`, uhid/input), `android.hardware.biometrics.face` feature XML,
`config_biometric_sensors` with `1:8:255` in the product calibration, and the HyperOS Settings face enrollment.

### Camera resets during the tests (24/12/2026)

With test vendor 3 the camera app reset the phone (a kernel panic from the ISP). Test vendor 4 (`797ec3f4…`, the 0.4.3
vendor plus only the secure provider pieces) added two switches in `/data/vendor/camera`: `hyos_seccam_notags` (the
provider reports no vendor tag sections) and `hyos_seccam_off` (the service loads the library but does not start the
provider). The reset came back with no vendor tags and with the provider off, so the secure provider is not the cause:
it is a camera regression of 0.4.2 and 0.4.3 (a request sent to the Samsung HAL without its anchor buffer, see
`docs/micam-adapter.md`, "No request without its anchor"), fixed in the adapter for 0.4.4. The face work can go on with
the provider as built; the phone keeps `hyos_seccam_off` until the next face test.

## Port module (25/12/2026, test build)

The owner chose to take the Samsung files from a recipe (`blobs/y2s`, the first Samsung recipe: see
`docs/blobs.md`, "Samsung recipes"): a GitHub runner downloads G986BXXSNHYB1 (SM-G986B, DBT) from the
Samsung server through samloader and returns the listed files. Its 12 files: the face HAL service,
`libFaceService.so`, `libsecfr_engine.so`, `libsecfr_model.so`, `vendor.samsung.hardware.biometrics.face@2.0.so`
and `libcamera2ndk_vendor.so` from the vendor, and from the system image the HIDL interface libraries
the LineageOS vendor lacks (`android.hardware.biometrics.face@1.0.so`, `android.frameworks.cameraservice.common@2.0.so`,
`device@2.0/2.1`, `service@2.0/2.1`), installed in the vendor; the test vendors took those six from the
S20 FE dump.

`devices/y2s/port/vendor/Samsung face unlock` (y2s and y2slte, `REQUIRES=FACE_UNLOCK=samsung`, the new
`device.conf` key, `BLOBS=y2s`, after `vendor/Xiaomi MIVI camera`):
- `compile.sh` installs the blobs (refusing a library the vendor already has) and builds
  `libhyos_secure_camera.so` with `scripts/seccam_build.sh`; the recipe goes to
  `/vendor/etc/hyos_face/y2s-blob.conf`;
- `files/`: `hyos990-face.rc` (the stock service definition: `vendor.face_hal`, `late_start`, user
  system, groups system input uhid), the VINTF fragments `hyos990-face.xml` (ISehBiometricsFace and
  IBiometricsFace, default) and `hyos990-seccam.xml` (ICameraProvider/internal/1, AIDL V1), and the
  `android.hardware.biometrics.face` feature;
- `apply.sh`: the service in `hal_face_default` (already a hal_face server in the LineageOS policy),
  `ISehBiometricsFace` as `hal_face_hwservice`, TEEGRIS (`tz_user_device`) and `/dev/s5p-smem`
  (`secmem_device`), cameraserver through the HIDL cameraservice (find, binder both ways, fds),
  `internal/1` as `hal_camera_service` and its interface line in `hyos990-micam.rc`. The first test
  build had `hal_face_default` permissive; since 25/12 it has the stock recipe instead (see "Enrollment
  and unlock working").

`product/Stock display calibration` adds `config_biometric_sensors` = `1:8:255` (sensor 1, face, weak)
to `AospFrameworkResOverlay` when `FACE_UNLOCK=samsung`; the AIDL fingerprint HAL stays out of the list.

Next: the system HIDL hashes from the scan, the fetch, a build and a vendor plus product test on the
S20+ (owner's go-ahead for the flash), then the enrollment in HyperOS Settings.

## HyperOS face unlock routing (25/12/2026)

The owner tried face unlock in Settings on the current phone (test vendor 4, without the port module): Settings opens
`com.android.settings/.faceunlock.MiuiFaceDataInput`, asks for the PIN and closes right after it, back to the lock
options (`MiuiFaceManager: getEnrolledFaces res: is null`; system_server `AuthService: No face sensors`). The HyperOS
framework (`miui-framework.jar`, `SystemServiceRegistryImpl$8.createService`) builds `MiuiFaceManager` in one of two ways:
with the device feature `support_tee_face_unlock` true (nezha, and so this port) and the system feature
`android.hardware.biometrics.face`, it wraps the AOSP `FaceManager` (TEE face path, through `FaceService` to a face
HAL); without the system feature it logs `isSupportTee is ture, but hasFeatureFace is false` and falls back to the
Xiaomi software service `miui.face.FaceService` (absent here). The port module adds exactly the missing pieces (the
feature file, `config_biometric_sensors` and the Samsung face HAL), so the HyperOS face screen should reach the Samsung
HAL once its images are installed. Open point for the test: the HyperOS enrollment passes a camera preview `Surface` to
`FaceManager.enroll`, which the HIDL 1.0 face HAL path does not take (only the AIDL HAL does), so the preview may stay
black during enrollment.

## First enrollments on the phone (25/12/2026, face test vendor 5)

Face test vendor 5 (`vendor_face5.img`, `1404f539…`: test vendor 4 with the port module, the anchor fix, the reclaim
module and a static vendor RRO `HyosFaceSensorOverlay` with `config_biometric_sensors` `1:8:255`) was flashed with the
owner's go-ahead. Each enrollment from Settings then failed at a new layer; what each layer requires:

1. **Fingerprint broken by the face entry (framework).** With any entry in `config_biometric_sensors`, `AuthService`
   passes the whole list to fingerprint, and `FingerprintSensorConfigurations.addHidlSensors` always adds a
   `defaultHIDL` instance (empty here); the AIDL fingerprint then ran a HIDL `FingerprintUpdateActiveUserClient`
   waiting for `IBiometricsFingerprint@2.1` forever (queue stuck, ~2 GB of log in 4 minutes). Fixed in
   `services.jar`: `AuthService$Injector.getFingerprintConfiguration` keeps only modality 2 (module
   `Samsung SehLights compatibility`; tested live by bind mount and a framework restart: queue clean, both sensors).
2. **Enrollment refused before the HAL (framework).** `FaceEnrollClient` adds the AIDL feature `DEBUG` (2) from its
   debug consent; the HIDL face adapter (`HidlToAidlSessionAdapter.enroll`) threw `IllegalArgumentException` in
   `convertAidlToFrameworkFeature`. Fixed in the same module: features without a face@1.0 equivalent are skipped
   (tested live: the enrollment reaches `SehBiometricsFace::enroll`, the TA loads, `initEnroll` succeeds).
3. **Face HAL crash on `AMessage` (vendor ABI).** `FaceRecognizer::notifyInitEngine` got a corrupt `this`: the HAL was
   built against the Android 13 VNDK `libstagefright_foundation` (AHandler/AMessage layout), the LineageOS one is
   newer. The stock one comes from `system/system/apex/com.android.vndk.current.apex` (now in the `blobs/y2s` recipe;
   it needs only libutils, libcutils, liblog and libc++). Tested live: the HAL started by hand in `hal_face_default`
   with `LD_LIBRARY_PATH` on a private copy gets past it (to integrate: a private directory and `setenv` in the rc).
4. **Camera HAL rejects the face stream (camera).** The face HAL opens camera 10 (the secure provider, HAL camera 5)
   with one output stream YUV_420_888 640x480, usage 3 (its `AImageReader` usage is hard-coded; "secure" is its own
   flag), rotation 270 in its config. `ExynosCamera::m_enumStreamInfo` takes a YCbCr_420_888 stream only with a
   physical camera id (refused for a non-logical camera: "Physical ID is enabled for Non Logical Cam (5)") or with
   Samsung stream option bits in `camera3_stream_t.reserved[0]` (bit 1 `YCbCr_420_888_STALL`, bit 2
   `THUMBNAIL_CALLBACK`), and reads that option only when `getSamsungCamera()` or `getSamsungSDK()` is set; otherwise
   it returns without stream info and `configureStreams` aborts ("privStreamInfo should not be nullptr"), killing
   `hyos_micam_service`. The LineageOS session never writes `reserved[]` (the HAL logged garbage `option(0xe6d9b060)`).
   Stock chain (G986BXXSDEVB1 dump, read only): `OutputConfiguration.option` (0 for HIDL vendor clients like the face
   HAL) → `CameraDeviceClient::createStream` → `Camera3Device::createStream` (extra int) → the stream's option →
   `SehStream.option` (`vendor.samsung.hardware.camera.device@5.0`) → `convertFromHidl` copies it to
   `camera3_stream.reserved[0]`. So on stock the face stream also arrives with option 0: what makes the HAL accept it
   is still open (the client flags from session parameters: the face HAL sends `samsung.android.control.cameraClient`
   0x8000004f, `shootingMode` 0x8000000e, `pafMode` 0x8000000b and the standard fps/af/exposure tags, all registered by
   the secure provider; the HAL derives `getSamsungCamera`/`getSamsungSDK`, the client index and the secure buffer
   "for shot mode" from them). A physical id patch in the session was tried and reverted.

Also needed later: `/sys/class/camera/secure/secure_sensorid` (read by the HAL), the secure heap for the frames, the
preview `Surface` the HyperOS screen passes (HIDL 1.0 has none), SELinux rules in place of the permissive domain.
Next step: an instrumented secure provider that logs the session parameters and stream fields the face HAL sends and
zeroes `reserved[]`, then the matching client/option values.

## Enrollment and unlock working (25/12/2026)

The instrumented secure provider (patch `0003`, live by bind mount) and the rest of the layers, in the order they
showed up on the SM-G985F:

4. **Session parameters dropped (cameraserver).** The Samsung secure camera lists its vendor session keys only in
   `samsung.android.request.availableSessionKeys` (0x80090000); the HyperOS cameraserver filters the session
   parameters by `android.request.availableSessionKeys`, empty for camera 5, so `cameraClient`/`shootingMode` never
   reached the HAL. Patch `0004` (CameraModule) merges the Samsung keys into the AOSP list: the HAL then logs
   `Samsung Camera Enabled`, `SHOT_MODE(22)` and "Use secure buffer for shot mode[22] m_scenario[2]", and takes the
   YCbCr stream through `m_enumExtraStreamInfo` (PREVIEW_CB, stream id 4) with option 0, the stock value. The stream
   option is not needed.
5. **Stream vector overrun (AIDL versions).** `hyos_micam_service` then crashed in
   `CameraDeviceSession::postProcessConfigurationLocked`, walking past the end of `requestedConfiguration.streams`:
   rodin's `libmicamera_aidl_*` (loaded first) link camera device/provider V2, the V1 and V2 NDK libraries export the
   same symbols, so `StreamConfiguration::readFromParcel` resolved to V2's and built 120-byte V2 `Stream`s (with
   `colorSpace`, -1 in the element tail) while the session, built against V1, stepped 112 bytes. The secure provider
   now builds against the frozen V2 (`HYOS_SECCAM_AIDL`, device `c03791dc…`, provider `5c3de5da…`, metadata 2; V2 only
   adds `Stream.colorSpace` and `StreamConfiguration.logId`, no methods).
6. **Lock of a protected buffer (gralloc).** In shot mode 22 the HAL adds usage bit 31, which this gralloc allocates
   from `secure_camera_heap` with `ION_FLAG_PROTECTED` (`mali_gralloc_ion_allocate`: bit 31 without bit 30 sets flags
   0x10010, heap 2048); ION refuses to mmap it, so `libGrallocMapperCamera`'s embedded `mali_gralloc_lock` failed on
   every buffer (`grallocHal->lock failed`, -38, `REQUEST ERROR`, `onDeviceError`, enrollment cancelled). The HAL maps
   a stream only when its usage has CPU bits (`needMmap = usage & 0x33`), and the face HAL's image reader asks
   `CPU_READ_OFTEN` although it hands the frames to the TA by handle. Patch `0003` removes the CPU bits from the
   usage the HAL sees for output streams in shot modes 22/23: frames then flow at ~14 fps to `sec_fr_engine` and
   `on_enroll_frame_SecureCamera`.
7. **Depth frame missing (face configuration).** The SEC_FR TA (its log is plain text in dmesg, `SW> sec_fr`) refused
   every frame: `not found Depth frame … [SL0 CE0 MD1 CP1 SF1 OCC1] … invalid 3Dimage data!!!` (status 1, "failed to
   create the face model" in HyperOS). `libsecfr_model.so` (`ExynosConfigFactory::makeConfigByChipset`) gives the
   Exynos 990 (`get_chipset` 3) `secure2PDConfig` only if `isSupport2PD()`, an exact match of
   `ro.product.vendor.device` against x1s, y2s, c1s, c2s, o1s, t2s; HyperOS sets `mivendor`, and y2slte is not in the
   list either. With the name y2s the HAL opens two streams (YUV 640x480 and the dual pixel 2PD data, 3648x342
   RAW16), the TA detects the face and the progress goes 15…100%: `enroll succeeds`, template stored, `BiometricLogger:
   Enrolled! Modality: face`, "Dados faciais 1" in Settings. The module patches the property name in the library to
   `ro.vendor.hyos.face_dev` (`props.txt`: y2s).
8. **Unlock lost after the match (framework).** The keyguard authenticates with operation id 0, and the Samsung HAL
   then sends `onAuthenticated` without a token; `HidlToAidlCallbackConverter.onAuthenticated` threw
   `ArrayIndexOutOfBoundsException` in `HardwareAuthTokenUtils.toHardwareAuthToken`. The `services.jar` edit turns an
   empty token into a zero token of the HAT size (69 bytes); the sensor is weak (`1:8:255`), so it never reaches
   keystore. Tested live: `Authenticated! Modality: face`, the keyguard unlocks.
   (Also in `services.jar`, found when the owner deleted the face afterwards: when a cached challenge is still in use,
   `HidlToAidlSessionAdapter.revokeChallenge` skips the HAL and reported `onError`, which `FaceRevokeChallengeClient`
   does not consume ("Current client is not an instance of ErrorConsumer"); the client never finished and every later
   face operation, the removal included, waited until a framework restart. The skipped revoke now finishes the client
   with `onChallengeRevoked`.)

Integration (module `devices/y2s/port/vendor/Samsung face unlock`, secure provider, `services.jar`):
- `compile.sh` extracts the Android 13 `libstagefright_foundation` from the VNDK APEX without mounting (`unzip`,
  `debugfs`, SHA-256 `1e922d7e…`), installs it as `libsecfr_foundation.so` and renames that dependency (and its SONAME)
  in place in `libFaceService.so` and `libcamera2ndk_vendor.so`; `LD_LIBRARY_PATH` in the rc cannot work (test vendor 6:
  the domain transition sets `AT_SECURE` and the linker drops it; the platform neverallows `noatsecure` from init for
  every domain). It also patches `libsecfr_model.so` (stock SHA-256 checked, offset 0x7457) to read
  `ro.vendor.hyos.face_dev`.
- `apply.sh` drops `typepermissive`: the grants follow the stock S20+ policy for `hal_face_default` (G986BXXSDEVB1
  dump), with this vendor's types: TEEGRIS (`tz_user_device`, `tee_device`, `tee_efs_file`, `vendor_tzdaemon_prop`),
  `secmem_device`, cameraserver, the HIDL token manager, the graphics mapper, `halclientdomain` +
  `hal_graphics_allocator_client` (the platform neverallows let only those find the allocator), `face_vendor_data_file`
  dirs and files, camera properties, and `vendor_hyos_face_prop` for the new property. The policy compiles with
  `secilc` and has the same 17 neverallow failures as the 0.4.3 vendor (none from these rules).
- `Samsung SehLights compatibility/compile.sh` gains the empty-token edit (checked against a clean decode: identical to
  the tested smali).

Test vendor 7 (`vendor_face7.img`, `4f4847ea…`, the module run for real on test vendor 4) was flashed with the owner's
go-ahead: the HAL starts from init as system in `hal_face_default`, enforcing, loads `libsecfr_foundation.so`, and face
unlock works (`Authenticated! Modality: face`, 0.94 s, `updateTemplate`, no face AVC); the template files of the root
test HAL were handed to system first. `services.jar` came from the bind mount (not in an image yet).

On vendor 7 the owner then deleted the face and enrolled again with the revoke fix: removal (`UnEnrolled`) and a
new enrollment under enforcing (15 to 100 % in 2.6 s, `Enrolled! Modality: face`); only reads of a `system_prop` and a
`vendor_hwc_prop` were denied, without effect.

## Enrollment preview and the HyperOS enrollment screen (25/12/2026)

`services.jar` gains `HyosSehFace` (source in `Samsung SehLights compatibility/java/src`, built by `java/build.sh`
against compile-only stubs with javac, d8 and apktool into `smali/`; `compile.sh` only copies the smali).

**Preview.** The Samsung HAL builds a preview (frames made by the SEC_FR TA from the secure camera frames) only for a
callback registered through `ISehBiometricsFace.sehSetCallback` (transaction 15): with the AOSP `setCallback` its
preview manager logs `createPreviewManager : don't need Preview`. The interface was read from the stock SM-G986B
`services.jar` (G986BXXSDEVB1): `ISehBiometricsFaceClientCallback` adds 8 `sehOnPreviewUpdated` (byte vector), 9
`sehOnAuthenticated` (oneway) and 10 `sehOnPreviewFrame` (shared memory); 8 and 10 carry width, height, format and
orientation, are two-way, and the HAL aborts on a missing reply status ("Failed HIDL return status not checked").
`HidlToAidlSessionAdapter` now calls `HyosSehFace.setCallback`, which registers a wrapper of the AOSP callback converter
through `sehSetCallback` (and falls back to `setCallback`); the aidl `FaceEnrollClient` hands it the preview
`Surface` HyperOS passes to `FaceManager.enroll` (`obtainSurfaceHandlesIfNeeded`, cleared in
`releaseSurfaceHandlesIfNeeded`). Frames are 640x480 NV21 (format 35, 460800 bytes), orientation 270; they are drawn
on a thread of their own, mirrored, rotated and clipped to the circle inside the screen's ring (43 % of the shorter
side). HyperOS sizes the buffer 640x480 (`setFixedSize`) for a portrait view; its own HAL queues landscape frames with
a buffer transform, which a Canvas cannot set, so the drawing is done in a portrait space mapped onto the buffer (the
first try came out as a tall ellipse). Properties for tests: `debug.hyos.face_preview.rotation`, `.mirror`,
`.swap_uv`, `.circle`, `.portrait`. The frames need the HIDL memory allocator: `apply.sh` adds `hal_allocator_client`
to `hal_face_default` (without it every frame logged `ashmem alloc fail`).

**Enrollment screen.** The HyperOS screen (`MiuiNormalCameraMultiFaceInput$NewMultiFaceEnrollFragment`, Settings)
stays in its "position your face in the frame" step, showing no hint, until it gets the Xiaomi help code 19 (help
`1019` from FaceManager, a vendor acquired code 19). That code runs `enterFaceInputStepAnimation`, which plays the
first ring segment and moves the step to 1. The other segments have an end listener that moves the ring on and, after
the fifth one, plays the success screen. The first segment has no listener: progress that arrives before code 19 plays
it at step 0 and the ring never moves again, which is what happened with the Samsung HAL (progress 85 → 0, screen
stuck, no success screen). `HyosSehFace`'s callback now sends a vendor acquired code 19 before the first enrollment
result of each enrollment (reset by a new preview surface, the last result or an error). The Samsung hints 1012
(`helpCode: 2012`) and 1014 reach the screen as Xiaomi codes 1012/1014, which it shows as its default "keep the face
in the frame" title.

Tested on the S20+ (test vendor 7, `services.jar` bound live, allocator rule added live with `ksud sepolicy`):
the preview shows inside the circle with the right orientation and colors, and with code 19 the screen enters the
input step, the ring runs its five segments (`endFaceInputProgressAnimation` up to step 5) and the success screen
appears; the owner finished the enrollment from it. The HAL still reads a few property areas it is not allowed
(`system_prop`, `vendor_hwc_prop`, `vendor_frc_prop`, `persist_debug_prop`), without effect.

Open: a build with the system and vendor changes (0.4.4); the M21s.

## M21s survey (27/12/2026, amethyst donor, owner's request)

What the M21s/F41 already has, read on the phone (LineageOS 24.0 9611 vendor, blobs of F415FXXS2CVK1, Android 12):
the SEC_FR trusted app (`/vendor/tee/00000000-0000-0000-0000-5345435f4652`, 8,315,237 bytes, `//SEC_TA_VERSION:2.1.1.3//`),
`/dev/s5p-smem` (`secmem_device`) and `/dev/tzdev` (`tz_user_device`), `CONFIG_SECURE_CAMERA_USE=y`, the `hal_face_default`
domain in the vendor policy, and the secure front camera: the LineageOS Samsung AIDL provider
(`android.hardware.camera.provider-service.samsung`, `ICameraProvider/internal/0`, no MIVI adapter on this platform)
lists five devices, `device@1.1/internal/4` front, `SECURE_IMAGE_DATA` only, 3264x2448; cameraserver shows apps four.
The fingerprint is the AIDL `IFingerprint/default` (sensor 0, strength 15). No face HAL, no face feature, no face service.

Missing, by the layers of the S20+ (sections above):
- **Files**: the Samsung face HAL of the F415F firmware (service, `libFaceService.so`, `libsecfr_engine.so`,
  `libsecfr_model.so`, `vendor.samsung.hardware.biometrics.face@2.0.so`, `libcamera2ndk_vendor.so`, the HIDL face 1.0
  and cameraservice 2.0/2.1 libraries, the VNDK `libstagefright_foundation` of that Android version). The Samsung
  server only serves the last builds, F415FXXS3CXD1 (INS, Android 12) and F415FUBS3CWK2 (ZTO); the vendor's TA is from
  CVK1, so the recipe should take the TA of the same firmware as the HAL when its version differs from 2.1.1.3. A
  `blobs/f41` recipe (`SOURCE=samsung`, fetched by the GitHub runner) like `blobs/y2s`.
- **Camera (layers 4 and 6)**: on this vendor the face HAL talks to the LineageOS provider itself, and camera 4 has the
  same gaps as the S20+ secure camera: `android.request.availableSessionKeys` is empty (the Samsung session keys would
  be dropped by cameraserver, patch `0004`), and the protected buffers of the secure shot modes would be CPU-mapped
  (patch `0003`). Both patches are in the LineageOS `hardware/samsung` provider code our secure provider comes from,
  so the 9611 provider (`android.hardware.camera.provider-service.samsung` and `camera.device-impl.samsung.so`) would
  be rebuilt from that source with them, instead of a second provider (no MIVI service to host it here). Layer 5
  (AIDL V1/V2 mix) does not apply without the MIVI libraries.
- **Face configuration (layer 7)**: `ro.product.vendor.device` is `mivendor` here too; the F415F `libsecfr_model.so`
  has to be read for its own device list and chipset path (the M21s front camera has no 2PD, so an RGB
  configuration is expected); same property patch as the S20+ if it checks the name.
- **Framework (layers 1, 2, 8, the revoke fix, `HyosSehFace`)**: all in `services.jar` through
  `platforms/exynos990/port/system/Samsung SehLights compatibility`, which the 9611 does not take; to be split into a
  module for both platforms (`REQUIRES=FACE_UNLOCK=samsung`).
- **Platform**: `FACE_UNLOCK=samsung` in `devices/f41/device.conf`, `config_biometric_sensors` `1:8:255` next to the
  fingerprint `0:2:15` in the f41 overlay, the face feature, the HAL rc/VINTF and the `hal_face_default` grants from the
  stock F415F policy. `/sys/class/camera/secure/secure_sensorid`, which the S20+ HAL reads, does not exist on this
  kernel; to see whether the F415F HAL needs it.

### F415FXXS3CXD1 files (27/12/2026)

`blobs/f41` (Samsung recipe, SM-F415F INS F415FXXS3CXD1, Android 12; scan run 52128359400, 5,843 files; fetch run
52129437128, 19 files) gives the face HAL of the M21s/F41:
- Its SEC_FR trusted app is byte-identical to the LineageOS f41 vendor's (SHA-256 `414e8e20…`, TA 2.1.1.3), so the
  HAL and the TA match without touching `/vendor/tee`.
- The stock rc is the S20+ one (`vendor.face_hal`, `late_start`, user system, groups system input uhid) and the stock
  manifest declares `ISehBiometricsFace/default` and `IBiometricsFace/default`; this vendor carries its own
  `android.hardware.biometrics.face@1.0.so`.
- Libraries the HAL needs that the LineageOS f41 vendor lacks: `libhidlmemory`, `android.hidl.allocator@1.0`,
  `libcamera_metadata` and `libmediandk` (system only), the HIDL cameraservice ones (in the recipe), and the Android
  12 `libstagefright_foundation` ABI (VNDK APEX in the recipe), as on the S20+ (layer 3).
- `libsecfr_model.so`: the device name comes from `ro.product.vendor.device` (default `f41` when empty) and only
  x1s, y2s, c1s, c2s, o1s and t2s get the 2PD configuration, so any other name, `mivendor` here, gets the secure RGB
  one the M21s needs: no library patch. The chipset comes from `ro.hardware.chipname`, else `ro.soc.model`, compared
  with names like `exynos9611`; on HyOS990 the first is empty and the second is `Exynos 9611`, so the module has to
  set `ro.hardware.chipname=exynos9611`.

### M21s implementation (27/12/2026, owner's request)

The four pieces of the survey, built and checked off the phone; a face test needs an image:
1. `port/system/Samsung face unlock in the framework` (both platforms, `REQUIRES=FACE_UNLOCK=samsung`, priority 21): the
   services.jar edits of layers 1, 2 and 8, the revoke fix and `HyosSehFace` (its Java source, stubs and smali moved
   too), taken out of `platforms/exynos990/port/system/Samsung SehLights compatibility` (which keeps lights, touch and the
   fingerprint discovery). The S20+ runs both modules in order (20, 21). Run on the M21s services.jar (amethyst): every
   pattern matched, the rebuilt jar has the three added classes.
2. `devices/f41/port/vendor/Samsung face unlock` (`BLOBS=f41`): the F415F HAL, rc, VINTF fragment and feature; the HAL
   libraries, `android.hidl.allocator@1.0` (recipe) and the HIDL cameraservice libraries; from the Android 12 VNDK APEX
   `libstagefright_foundation` (as `libsecfr_foundation.so`, renamed in place as on the S20+), `libhidlmemory` and
   `android.hidl.memory.token@1.0` (`libcamera_metadata` and `libmediandk` come from the system through the vendor
   namespace links); `ro.hardware.chipname=exynos9611`; the `hal_face_default` grants of the stock F415F policy
   (applied to a clean f41 vendor policy and compiled with secilc).
3. `scripts/camera_provider_build.sh` and `modules/exynos9611/camera_provider`: the LineageOS provider rebuilt as one
   executable with the session key merge (`0001`), no CPU usage in the secure face shot modes (`0002`) and the
   HandleImporter include fix (`0003`), the f41 board options (`flags-f41.txt`: 64-bit usage, Samsung reserved fields,
   `EXTRA_IDS=4`). Tested on the M21s with a bind mount (from a tmpfs: `/data` is nosuid, so init could not run it from
   there): 4 public cameras and 5 HAL devices as with the vendor binary, and camera 4 now lists 10 session keys,
   `cameraClient` and `shootingMode` among them. With the device tree's `4,20,23,50,52` it listed 9 devices and
   cameraserver 8 cameras, so only 4 is kept. The camera app was not opened (phone locked).
4. `FACE_UNLOCK=samsung` in `devices/f41/device.conf` and `config_biometric_sensors` `1:8:255` in the f41
   `AospFrameworkResOverlay` (`product/Panel calibration`).

### M21s test (27/12/2026)

The image of the four pieces booted (enforcing): `vendor.face_hal` runs as `hal_face_default`, BiometricService lists
sensor 1 (modality 8, FaceProvider/defaultHIDL) and the apps still see four cameras. The first enrollment ended on the
success screen but nothing was stored: the SEC_FR TA accepted the frames (remaining 85, 70, 50, 40, 35, 30, 20), and
5.6 s in the screen cancelled the enrollment. HyperOS's `NewMultiFaceEnrollFragment$9.onEnrollmentProgress` ignores
the remaining value: any progress sets its last step (`FACE_INPUT_MULTI_STEP`, 5) and its success flag, its ring runs
to the success screen and the screen stops the enrollment (the Xiaomi HAL reports progress once, at the end). On the
S20+ the HAL finished within the ring's animation, so it was not seen there. `HyosSehFace`'s callback now passes on
only the result with nothing remaining (code 19 still goes first, now also when that is the first result). Tested on
the M21s with the rebuilt `services.jar` bound over the system one (system_server restarted): one face enrolled,
unlock accepted (`dumpsys face`: count 1, accept 1, reject 0).
