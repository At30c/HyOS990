# S20+ ultrasonic fingerprint on HyperOS

State on 20/11/2026: the fingerprint option appears and enrollment starts, but **does not
finish**. The investigation was paused by the user's decision. This document keeps what was
already done, what was ruled out and how to resume.

## What already works (recorded in modules)

| Problem | Fix | Where |
|---|---|---|
| Framework without sensor (`BiometricServiceRegistry: No sensors found`) | `config_biometric_sensors = 0:2:15` in `AospFrameworkResOverlay` | `product/Stock display calibration` (`recursos.pl`) |
| Option hidden (`FingerprintServiceStubImpl.isFpHardwareDetected`) | `persist.vendor.sys.fp.vendor=qbt2000` | `vendor/Samsung fingerprint on HyperOS` |
| Sensor treated as rear-mounted | `ro.hardware.fp.fod=true` and position `627,2388` with `186,186` (center 720,2481 of the Samsung `SemUdfpsHelper`) | same module |
| Screen dimmed during fingerprint (`MiuiGxzwOverlayView`, alpha 0.5) | `ro.hardware.fp.fod.c=true`, the nezha value, which is also ultrasonic | same module |
| Xiaomi SurfaceFlinger dimming | `ro.vendor.mi_sf.disable_mifod_flag=true` | same module |

## What fails

1. **Trustlet error 48.** `securefp: do_enroll_stub failed : 48` appears right after
   `SG_DBG 0x00050002`. The HAL logs `BAuthSensorControl_DeviceEnableInt Enable Error : -1`
   and returns `onError(8, 1001)`. In the 20/11 session, enrollment only got past this point
   in three attempts (04:33, 04:37 and 04:44), all shortly after restarts of the interface.
   After that, all gave 48, including with 10 s between attempts and with the touchscreen
   FOD mode off. The cause was not identified.
2. **No finger detection.** When it gets past 48, the HAL enables `ENABLE_WUHB` on the
   `qbt2000` and waits in `QFPControl_DeviceWaitInt`. No interrupt arrives within 60 s
   (`onError(3, 0)`, timeout), even with the finger on the reader.

## Findings

- In the kernel, `sec_ts` only logs `FOD: PRESS`; nothing links the event to the sensor. The
  `sec_ts` command `fp_int_control` enables the INTR2 output of the touch chip. Together with
  `set_fod_rect,566,2327,874,2636` and `fod_enable,1,1,0`, all three were accepted (`OK`),
  but the following attempts gave 48. The two were turned off again (`fp_int_control,0`,
  `fod_enable,0`). The old name `fod_rect` does not exist; the correct one is `set_fod_rect`.
- `/sys/class/lcd/panel/fingerprint` only stores the value and does not act on the panel.
- The LineageOS Samsung AIDL HAL (`android_hardware_samsung`, `aidl/fingerprint`,
  Apache-2.0) loads the same `libbauthserver.so`. It sends
  `request(SEM_REQUEST_TOUCH_EVENT=22, 2)` in `onPointerDown` and `22, 1` in `onPointerUp`
  (conditioned on `request_touch_event`).
- The Xiaomi FOD UI (`MiuiGxzwIconView.onTouchDown`) does not notify the framework or the
  HAL. On Xiaomi devices, the touch reaches the sensor through a dedicated driver.
- The `ISehBiometricsFingerprint@3.0` interface only adds `sehRequest` to the ten methods of
  `IBiometricsFingerprint@2.1`. The transaction code is 11, with the signature
  `sehRequest(uint32 cmd, uint32 param, vec<uint8>)` → `(int32, vec<uint8>)`. It was
  validated on the device: `GET_SENSOR_STATUS` (6) returned `100040` (OK).

## Diagnostic tool

`scripts/fingerprint_seh.sh` builds `configs/fingerprint/SehTest.smali` into a jar in
`out/tools/fingerprint-test/` and runs it on the device as root:

```bash
scripts/fingerprint_seh.sh request 6 0     # sensor status
scripts/fingerprint_seh.sh touch-loop 6    # 22,2 / 22,1 while waiting for the finger
```

`touch-loop` has not been validated yet: all attempts at that time gave error 48 before the
finger wait.

## Possible next steps

1. Validate, after a clean boot, whether 48 disappears. If so, run `touch-loop` with the
   finger on the reader.
2. If the touch notification works: create the bridge in system_server, with an input
   monitor on the reader area while enrollment or authentication is active, calling
   `sehRequest(22, 2/1)` over HwBinder.
3. Bigger alternative: build the LineageOS Samsung AIDL HAL and add touchscreen reading to
   it.

## Resumed on 20/11/2026: touch notification and missing /efs

- **Touch notification.** `scripts/fingerprint_seh.sh bridge` compiles
  `configs/fingerprint/java/hyos/FodTouch.java` (with `javac` and `android-d8`, both in the
  catalog, group `fingerprint-test`) and starts on the device a bridge that reads `sec_ts`
  (`/dev/input/event2`, 0..4095) and sends `sehRequest(22,2)` when the finger enters the
  reader area and `22,1` when it leaves. It is the same thing the LineageOS Samsung AIDL HAL
  does in `onPointerDown`/`onPointerUp`. With it, the HAL wait ends
  (`QFPControl_DeviceWaitInt Exit with 4`), but the capture comes out as
  `SEM_FINGERPRINT_EVENT_CAPTURE_FAILED` (10006). Then the HAL restarts enrollment with the
  finger still touching, and the trustlet returns 48.
- **Stock commands.** One UI's `SemUdfpsTspManager` sends `fod_enable,1,1,0`,
  `set_fod_rect,…` and `set_temperature,1` (start of capture). Applied live, they were
  accepted (`fod:1`, `FOD: PRESS` in the kernel), but the capture kept failing.
- **Probable cause: missing `/efs`.** Stock mounts the `sec_efs` partition (sda2) at `/efs`
  on the `on fs` trigger of `init.exynos990.rc`. `libbauthserver.so` uses `/efs/biometrics`
  as a fixed path, and the partition contains `biometrics` from 03/11/2020 (factory
  calibration, 1.4 MB). `vaultkeeper`, `gatekeeper`, `tee` and `prov` also live there. The
  root of the HyperOS system has no `/efs`, so the `mount` failed silently. The new module
  `system/Samsung EFS mount point` creates the directory (`efs 0 0 755`,
  `u:object_r:efs_file:s0`, as on stock). Validation on the device is pending.

## 21/11/2026: first samples accepted and a race in the touch notification

Still without the system with `/efs` installed, with the bridge and the TSP commands active
live, enrollment started accepting samples (`out/logs/fp-enroll-2146/logcat.txt`). The HAL
sends `10001`→`10005` and `onEnrollResult(fid=1, rem=94)`, then `rem=88`, and the Settings
progress bar advances. The remaining failures:

- **01:44:46.** `onError 5` (CANCELED). It was not a fingerprint failure: the enrollment
  screen went to the background (`wm_pause_activity … userLeaving=true`) and Settings asked
  for `cancelEnrollment`.
- **01:45:06, third touch.** The qbt2000 `Finger Down` interrupt and the bridge's
  `sehRequest(22,2)` arrived in the same millisecond, and the request arrived 1 ms earlier.
  In the HAL, 22,2 calls `DeviceWaitAbort` (the same path as `cancel()`). The wait returns
  with `EINTR` (`BAuthDeviceWaitInt sys call failed : 4`), the HAL treats it as
  `CAPTURE_FAILED` (10006) and restarts enrollment with the "touching" state. The trustlet
  refuses (`do_enroll_stub failed : 48`), the HAL sends `onError(8, 1001)` and Settings
  closes. In the successful touches, the interrupt arrived 1 to 11 ms before the request. In
  other words, the error 48 observed since 20/11 is this race.

Bridge change: 22,2 is sent with a delay (default 80 ms, fourth argument of `bridge`). If the
finger leaves before the delay, the request is dropped and 22,1 is not sent. A single thread
sends the requests, to keep the order. Capture already starts when the interrupt arrives
(trustlet command 3 before 22,2), so the delay does not postpone the reading. Retest pending.

### Dimming confirmed live (21/11/2026)

With the new bridge, enrollment finished, but the screen still dimmed during the reading.
The device still had the old vendor, without the props of the module
`vendor/Samsung fingerprint on HyperOS`. `ro.vendor.mi_sf.disable_mifod_flag=true`, applied
live with a SurfaceFlinger restart, did not remove the dimming. It comes from SystemUI's
`MiuiGxzwOverlayView` (window `hbm_overlay`). `MiuiGxzwManager` only creates that window when
`GXZW_LHBM_FINGER` (`ro.vendor.localhbm.enable`) and `GXZW_CFOD_FINGER`
(`ro.hardware.fp.fod.c`) are false. With `ro.vendor.localhbm.enable=true` live and SystemUI
restarted, the user confirmed the dimming was gone. The module already declares
`ro.hardware.fp.fod.c=true`, the nezha's own value, which satisfies the same branch, so the
module did not change. The generated vendor still has to be installed to validate without
the live props.

### Touch notification integrated into system_server (21/11/2026)

The test bridge was moved into `services.jar`, in the module
`system/Samsung SehLights compatibility`:

- `java/HyosFodTouch.java` is the reference source. `scripts/fingerprint_seh.sh smali`
  generates `smali/HyosFodTouch.smali` and `smali/HyosFodTouch$Acao.smali` (javac, d8 and
  apktool from the catalog). `Acao` is static because d8 3.3 fails on the
  `MethodParameters` that javac 21 writes into non-static inner classes.
- `HyosFodTouch.iniciar()` is called at the start of `HyosTouchPower.atualizar` (at
  `systemReady` and on every settings update; only the first call counts). It creates a
  queue (`HandlerThread`), applies `fod_enable,1,1,0`, `set_fod_rect,566,2327,874,2636` and
  `set_temperature,1` to `/sys/class/sec/tsp/cmd` and starts the thread that reads
  `/dev/input/event2`.
- `HyosTouchPower.tela` calls `HyosFodTouch.telaLigada()` when touch reopens (`enabled`=2),
  to reapply the commands after a chip reset.
- The touch logic is the one from the validated bridge: 140 px area around (720, 2481), 22,2
  with an 80 ms delay, short touches dropped, and 22,1 only after a 22,2.
- SELinux: `system_server` already reads `input_device` and is a client of
  `hal_fingerprint_hwservice`, the context the Samsung vendor also uses for
  `ISehBiometricsFingerprint`. Writing to the TSP `cmd` was already done by D2TW.

Unlocking with the screen off (AOD) remains out of scope: in low power, sec_ts does not
deliver coordinates to `/dev/input/event2`. Validation on the device pending. After installing
the system, do not run the test bridge at the same time, because the notifications would be
duplicated.
