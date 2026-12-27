# HyOS990 face HAL

`android.hardware.biometrics.face-service.hyos`: the AIDL face HAL (`android.hardware.biometrics.face` V4,
`IFace/default`) of HyOS990, over the Samsung face engine of the vendor (`libFaceService.so`). Design, mapping and
history: [docs/face-hal.md](../../../../docs/face-hal.md).

- `SamsungFaceService.h`: the exported methods of `android::FaceService` (Samsung), declared for their mangled names.
- `Engine.*`: the engine singleton (`FaceService::getPointer`) and the Samsung client callback
  (`ISehBiometricsFaceClientCallback`, implemented in process; its reconstructed `.hal` is in `hidl/`).
- `Session.*`: the AIDL session; HyperOS conventions (Xiaomi acquired code 19 as the steps of the enrollment ring, a
  single enrollment progress at the end, the engine's hints filtered for HyperOS Settings and the lock screen).
- `Preview.*`: the enrollment preview, NV21 frames of the trusted app written into the Surface of
  `FaceEnrollOptions.surfacePreview`, rotated and mirrored by the buffer transform (`debug.hyos.face_preview.transform`
  and `.swap_uv` for tests).
- `Face.*`, `service.cpp`, the rc and the VINTF fragment.

Built by `scripts/face_hal_build.sh` (`configs/face-hal/CMakeLists.txt`) and installed by the vendor face module of the
device (`FACE_UNLOCK=hyos`). GPL-3.0-or-later (At30c); the token conversion follows the LineageOS Samsung fingerprint
HAL (Apache-2.0).
