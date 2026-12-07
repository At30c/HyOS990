# Galaxy S20+ LTE (y2slte, SM-G985F): device guide and record

This file belongs to the `y2slte` device. It is the device's memory for agents: read it, and
`devices/y2s/AGENTS.md`, before working on y2slte, and add an entry for every delivery. The rules of
`devices/y2s/AGENTS.md` apply here too, the repository owner and their agents included:
- device work stays in `devices/y2slte/`;
- everything else is the base, which only the repository owner changes (root `AGENTS.md`);
- every delivery is recorded below.

## How it relates to y2s

`INHERITS=y2s`: the y2s keys load first and the `devices/y2s/port` modules apply before the ones in
`devices/y2slte/port`. The phone is the same as the S20+ 5G except for the modem. This device keeps:
- the SM-G986B vendor base (LineageOS `y2s`), the partition layout and the AVB inputs, inherited
  from y2s;
- its own kernel (`y2slte.config`, which sets `CONFIG_MODEL_Y2SLTE`), its own DTBO
  (`configs/kernel/lineage/y2slte.cfg`), model `G985F` and `PRODUCT_MODEL=SM-G985F`.

A y2s change reaches this device as well. To change only y2slte, put the key in this `device.conf`
or a module with the same partition/name in `devices/y2slte/port/`.

## State

This is the device the beta is built and tested on: the repository owner's phone. All device
validation so far ran on it. What works and what does not is kept for users in
`docs/beta-status.md`; the hardware and the limits are in `devices/y2s/AGENTS.md`.

Pending on the device (03/12/2026):
- the phone runs the 0.2.8 test build since 04/12/2026 (slot `_a`, merged; record below): D2TW `0025`
  (confirmed) and NFC (reads cards, 04/12/2026) checked; the other 0.2.7 changes still need checking;
- NFC: NDEF tags, payments (HCE) and the NFC Tools re-detection of a bank card (record below);
- the ShitBootloader slot rollback test with an A/B OTA;
- the eSIM losing the network, and mobile data on it;
- the lags the owner started seeing on 03/12/2026 (phone on a build before 0.2.6; check `ro.hyos.version`): to be investigated on
  the device; no cause known yet. They show mostly when switching between apps and when opening the
  control center (both are blur-heavy HyperOS animations: launcher/recents and SystemUI). Main
  suspect: the kernel started through the ShitBootloader kexec (0.2.5, patches `0017`/`0018`) not
  restoring DVFS/power state as a direct S-Boot boot does; compare both boots on the same gesture.
  Live check (03/12/2026, phone on 0.2.6 slot `_b`, kexec boot, Spotify over Bluetooth): CPU 630%
  idle, but SystemUI drew about 52 frames/s at rest (43% CPU, the `DynamicIslandWindow` layer) while
  music played, and 0 frames/s with the music paused: the island music animation keeps the CPU and
  GPU busy. During recents the GPU hit 99% busy at 377-572 MHz (Mali interactive governor, one step
  every 30 ms; hyperos_perf floors anim 572, launch 702 MHz). Load average 16 is only TEEGRIS
  `tz_worker` threads in D state. Also seen: BIG/MID/LITTLE/ISP/NPU thermal zones stuck at 10 C, and
  a `bcm477x_wq` (GPS) kworker and the sensors HAL at about 13% CPU each. Next: compare the lag with
  music paused and playing. Music paused: slightly better, still lags.
  Perfetto trace (25 s, 3 app switches and 3 control center openings; my own sysfs sampler was still
  running and added about 15 s of CPU, so contention is overstated):
  - SystemUI 147/341 frames over 16.7 ms (max 255 ms). The main thread mostly sleeps in
    `syncAndDrawFrame`/`postAndWait` (waiting for its RenderThread on the NotificationShade).
  - The RenderThread waits in `waitForBufferRelease` (1.85 s), `Vulkan finish frame`/`QueueSubmit`
    (1.5 s, peaks of 211 ms) and one 147 ms image memory allocation.
  - The SurfaceFlinger main thread was runnable 3.2 s against 2.7 s running: it is SCHED_OTHER
    (nice -20), while its RenderEngine and binder threads and the HWC are SCHED_FIFO.
    `getDeviceCompositionChanges` peaks at 66 ms.
  - Other CPU in the window: Pinterest in the background 12.9 s, `kswapd0` 6.8 s, TikTok, Outlook and
    `dex2oat`.
  - Panel at 1440x3200 60 Hz (the 1440 modes have no 120 Hz).
  - Setting the SF main thread to SCHED_FIFO 2 live (`chrt`, until reboot) gave only a slight
    improvement.
  - Lock/unlock after the live `chrt`: the SF main thread stayed SCHED_FIFO 2, so the screen cycle (AOD:
    DOZE, not OFF) does not drop it. Open: whether SF started without RT on this boot or something
    (Xiaomi perf scheduling?) dropped it later. Check right after the next reboot and hours later; and
    compare at FHD+ 120 Hz.
  - After the 0.2.8 boot (04/12/2026) the SF main thread was SCHED_FIFO (policy 1, prio 97 = RT 2)
    from the start, so it starts right and loses RT later; check again hours after a boot.
  - Side note: the updated launcher APK (from GetApps, 02/12) has no `classes.dex`, like the stock
    nezha one, so ART reports SKIPPED; that is not the cause.
  - `input keyevent` is refused (INJECT_EVENTS), so HyperOS "USB debugging (security settings)" is off.
- (fixed on 04/12/2026, see the record) a second fingerprint could not be enrolled since the 0.2.5 update (03/12/2026 report). The first
  enrollment with the HyOS990 fingerprint HAL worked on 02/12. The enroll screen opens and closes at
  once with "could not, try again": the enrollment fails at its start, most likely
  `ss_fingerprint_enroll` refusing (Session::enroll logs `ss_fingerprint_enroll failed: <code>` and
  sends UNABLE_TO_PROCESS), for example the Samsung TA rejecting the auth token or a full template
  store. Collect the logcat of the attempt (HAL, `FingerprintService`, Xiaomi enroll UI) and the
  enrolled list. After the same update, banking apps asked to log in again because the biometrics
  changed: consistent with the new HAL being a new fingerprint sensor for Android (keystore keys
  bound to biometrics are invalidated once). It also hints that data of the old HAL may still be in
  the TA or `/data/vendor/biometrics` (hypothesis "stale template store").

## Record

Until 03/12/2026 the history of this device is in the root `AGENTS.md`. New entries go below,
newest last.

- 03/12/2026 — Device file created (owner request). No key changed here; the partition and
  hardware keys are inherited from y2s (`devices/y2s/AGENTS.md`).
- 03/12/2026 — `docs/beta-status.md` warns testers updating from 0.2.4 or older: biometric apps ask
  to log in again once (new fingerprint HAL = new sensor for Android), and enrolling another
  fingerprint may fail (under investigation). Docs only; not published (the source repo is not updated
  yet).
- 03/12-04/12/2026 — Dolby fix tested with a 0.2.8 test build (owner request: test on the device
  before committing).
  - The phone was on 0.2.6 slot `_b` (installed by update_engine at 05:27 on 03/12, kernel #24),
    not on 0.2.7. The 0.2.6 base had been deleted, so the eight logical partitions of slot `_b` were
    copied (`su -c cat /dev/block/mapper/<p>_b` through `adb exec-out`) to `out/ota/base/0.2.6/`
    with `base.txt` (timestamp 1796282702). Seven hashes match the 0.2.6 build images recorded in
    `out/ota/release-0.2.6/origin.txt`; system_dlkm differs (ext4 metadata written at mount; shipped
    full by `ota_payload.sh`).
  - VERSION 0.2.8, `./build.sh y2slte --from images --to images --fast` rc 0
    (`out/logs/build-0.2.8-images.log`), `ota_payload.sh y2slte --base out/ota/base/0.2.6 --output
    out/ota/test-0.2.8` rc 0 (`out/logs/ota-0.2.8.log`): full 5.87 GB, incremental 581 MB.
  - Applied with `update_engine_client --update ... --follow` as root: `kSuccess`, postinstall wrote
    `/mnt/rescue/hyos990-boot/boot_a.img`. Reboot: 0.2.8 on slot `_a`, then merged
    (`Update state: none`).
  - Dolby: turned on in Settings, the state file was written (enabled 1), no AVC denials; after
    another reboot the owner confirmed Dolby Atmos still on.
- 04/12/2026 — Second fingerprint enrollment investigated (logs `out/logs/fp-enroll-20261204/`).
  - Failure: the trustlet refuses the first capture of `ss_fingerprint_enroll` about 200 ms after
    trustlet command 3 (`SG_DBG 0x00050002 ... 781` then `... 1346`, `do_enroll_stub failed : 48`;
    HAL `legacy: error 1001`, Settings `onError(8, 1)`). It happens before any touch and in every
    attempt (four, the same in each).
  - Ruled out:
    - a stuck HAL state (the HAL restart did not help);
    - the uninitialized `hw_auth_token_t` of `translate()` (`version` byte left as stack garbage):
      fixed in `modules/exynos990/fingerprint/Legacy2Aidl.h` (`hat = {}`, `HW_AUTH_TOKEN_VERSION`),
      run live from a tmpfs bind mount (a bind from `/data` fails: `nosuid_transition`); still 48;
    - (not ruled out after all) a forced calibration at enroll (`resetprop
      ro.vendor.fingerprint.force_calibrate true`, `request(21,1)` returned 0) still gave 48 in that
      attempt, because the new bin is saved after the capture; it is what fixed the next one;
    - a full template store: only `User_0_1tmpl.dat` exists. No AVC denials.
  - Cause (confirmed): the ultrasonic background calibration (CBGE). On 27/11 the trustlet had 8
    temperature bins (28-37 C); now it has 3 (28.5, 33.4, 36.2 C). The `meta/cbge_*.dat` files
    have not changed since 30/11 15:56. The 02/12 enrollment that worked ran at 33.2 C, next to the
    33.4 bin; the failures ran at 30.2 C. The forced calibration of the 03:31 attempt created bin 3
    (30.26 C, `cbge_3.dat`) about 1.5 s after that attempt failed; the next attempt (03:35, 30.25 C)
    enrolled the second fingerprint (`fid=2`, count 2). Fix in the base (root `AGENTS.md`).
  - Live check of the final HAL (tmpfs bind mount, until reboot): both fingerprints unlock,
    `generateChallenge` asks for the calibration (`result=0`), an enrollment started without 48.
  - On 27/11 the old Samsung HIDL path finished four enrollments in a row, so the TA does accept
    more than one fingerprint.
- 04/12/2026 — Wi-Fi report (a tester: only the setup network connects), reproduced on this phone
  with the "Galaxy M21s 45D1" hotspot (WPA2/WPA3): association rejected with SAE+PSK. Fixed in the
  base (`product/Broadcom Wi-Fi WPA3`, root `AGENTS.md`); validated live with the patched overlay
  bind-mounted (from the `/mnt/fptest` tmpfs, until reboot): the hotspot connected with PSK.
- 04/12/2026 — The owner confirmed double tap to wake working on the 0.2.8 test build (kernel with
  patch `0025`, low power sensitivity on every entry). `docs/d2tw-aod-samsung.md` and
  `docs/beta-status.md` updated.
- 04/12/2026 — NFC test (0.2.8 test build; logs and NCI snoops in `out/logs/nfc-test-20261204/`).
  - Result: NFC works with the HyperOS `Nfc_st` service on the Samsung S.LSI chip (HAL
    `android.hardware.nfc-service.sec`, firmware 61.0.4, LineageOS y2s RF registers). A MIFARE
    Classic card and a bank card (ISO-DEP type A) are activated (`61 05`); NFC Tools shows IsoDep
    and NfcA and APDUs flow (NDEF select → `6a 82`).
  - The first taps failed because the NFC antenna of this unit was disconnected from the main
    board (hardware; the owner reconnected it). Without it the chip only sent the Samsung
    notification `6f 3f 01 09` every ~5 s while a card was near, and never `61 05`. That led to a
    wrong suspicion of the ST stack in `Nfc_st` and of the y2s RF registers; both are cleared.
  - Live test of the AOSP NFC stack on the way (kept for reference): `NfcNciApex.apk` and
    `libnfc_nci_jni.so` from the LineageOS 24.0 `com.android.nfcservices.capex`, signed with the
    project key and bind-mounted over `/system/app/Nfc_st` (exec tmpfs; `/mnt` is noexec).
    - It crashed system_server in `systemReady` ("Signature|privileged permissions not in
      privileged permission allowlist"), and the device rebooted (reason `reboot`, no kernel panic).
      With `resetprop ro.control_privapp_permissions log` it ran. Not needed now.
    - After that reboot `Nfc_st` crash-looped (`RECEIVER_EXPORTED`, empty `uses_libraries`):
      `/data/system/package_cache/*/Nfc_st-*` still held the AOSP parse, and the real APK (2021
      mtime) is older than the cache entry, so PackageCacher reused it. **After any live APK swap
      under /system, delete its package_cache entry before rebooting.**
  - Open points:
    - In NFC Tools a bank card held still is re-detected about once a second: after the app's
      DESFire GetVersion (`90 60 00 00 00`), which the card never answers, the chip refuses the
      ISO-DEP NAK presence check (`21 10` → `41 10 01 03`) four times and libnfc declares the tag
      lost. Not yet compared with another phone (same card and app).
    - After the MIFARE Classic read failed, the ST NCI layer of `Nfc_st` (`StNfcPropNci`) injected
      fake `CORE_RESET_NTF`s ("Message was not acked (twice)"); not seen in the bank card read.
    - NDEF tags and payments (HCE) not tested.
- 04/12/2026 — 0.2.8 published through the Updater (full + incremental from 0.2.7; root
  `AGENTS.md`). The phone still runs the 0.2.8 test build (older timestamp), so the Updater should
  offer the release as a full update; not checked yet.
- 06/12/2026 — MIVI camera vendor image flashed on the test unit (owner's request: the device's
  own vendor with the module added, faster than a full build; root `AGENTS.md` 05/12 night entry
  for why `IBGService` needs it).
  - `vendor_a` and `odm_a` (0.2.8) dumped with `dd` (SHA-256 checked against the block devices),
    kept as the backup in `out/micam-vendor/y2slte/device/`; unpacked with
    `scripts/unpack_partitions.sh`; the `vendor/Xiaomi MIVI camera` module laid over them with
    port.sh's register rules by `out/micam-vendor/y2slte/apply_micam.sh` (remove.txt, files/,
    `scripts/micam_stack.sh` output with adapter `result.iueNcx`, fs_config/file_contexts,
    apply.sh SELinux), plus the test kit's pieces: the test resize plugin
    (`com.xiaomi.plugin.memcpy.so`, `hyos_micam_resize`), the Stable-C mapper with raw handles and
    the real ALLOCATION_SIZE, the debug `mivisettings.json` (Mivi3 logs on) and
    `hyos_micam_probe`. EROFS lz4hc,9 with the original UUIDs, AVB footers with the project key.
  - Checks before flashing: the whole policy (the phone's system/system_ext/product CIL with the
    new vendor and odm) compiled with secilc as init does; the vendor `precompiled_sepolicy` is
    not used on this phone (its system hashes differ), so the CIL change is enough.
  - The super had no free space: three stale COW partitions of an already merged OTA
    (`mi_ext_a-cow`, `odm_a-cow`, `product_a-cow`, 3.4 GB; OTA state empty, no snapshots) filled
    it. In OrangeFox fastbootd (`adb reboot fastboot`): `fastboot delete-logical-partition` on
    the three, `fastboot flash odm_a` (28 KB → 46 MB) and `vendor_a` (267 → 258 MB). fastbootd
    shows an empty `current-slot` (OrangeFox drops the slot suffix), so the `_a` names were given.
  - Booted (boot completed in ~60 s), block devices match the images; `hyos_micam_service` runs
    from init as `hal_camera_default`, `IBGService/default` is registered, cameraserver lists 5
    cameras (3 Samsung + 2 MIVI mocks).
  - After a reboot the camera app only opens once the PIN is entered (CE storage; the app is not
    direct-boot aware: "Activity class ... does not exist").
  - Photo tests (root `AGENTS.md` 06/12 entry for the fixes): `platform_app_36` was denied
    `IBGService` (vendor_a reflashed with the fixed CIL), then the graphs (port 3) and the
    adapter (NV12 photo frames) were tested with bind mounts over /odm and /vendor
    (`/data/local/tmp/hyos-graphs`), then both images rebuilt and flashed again. Result: photos
    saved by the HyperOS camera app, 4032x3024, right colors (`IMG_20261206_103151.jpg`, logs
    `out/micam-vendor/y2slte/test-logs/`). The vendor image is 4 KB larger than the first one
    (fastboot resized `vendor_a`).
  - Scaler (root `AGENTS.md` 06/12 scaler entry): odm_a reflashed with the graphs and rodin's memcpy
    plugin patched by `scripts/micam_stack.sh` (byte-identical to the kit copy), vendor_a three
    times with the new service: libyuv box filter (SEGV past the app buffer, then fixed), the
    packed fix (preview at ~18 fps, app closed with ERROR_CAMERA_DEVICE after ~2 s: run
    `20261206T134832Z`), then the bilinear filter without `xiaomi.performance.dump.enabled`
    (vendor SHA-256 `653efa1c…`, block device checked); then the graphs with the virtual-sink
    and per-sink scaler fixes tried with a bind mount over `simplepreview.json` (the file is
    pushed under a new name: a pushed file relabeled `vendor_configs_file` cannot be
    overwritten by shell), and vendor `bbe4a506…` + odm `c8d5327f…` flashed together (banded
    scaler, 30 rewritten graphs), then odm `8bb27b4f…` with the chained scalers (tested first
    with a bind mount; run `20261206T141437Z`: preview without drops, photos saved, but the app
    preview was green), then odm `5c559d0f…` with rodin's virtual-sink shape (bind-mount run
    `20261206T143244Z`: live preview, photo saved; block device checked; after the reboot, run
    `20261206T143959Z`: live preview and photo `IMG_20261206_114012.jpg`, 4032x3024). The app
    ignores a synthetic tap on the shutter while the preview requests fail; the volume key
    (`input keyevent KEYCODE_VOLUME_DOWN`) also takes a photo. The mkfs.erofs of the repack is the
    project one (`out/tools/erofs-utils`, 1.8.4); the system 1.9 failed with EINVAL.
  - Step 5 (root `AGENTS.md`, post-processing entry): vendor `2ee6780d…` and odm `7e051652…`
    flashed with the `filter` and `watermarkV2` plugins and the snapshot graphs without the gain
    map branch (`out/micam-vendor/y2slte/apply_stage.sh` lays a newer stack); then odm
    `5c559d0f…` (virtual-sink preview graphs), vendor `4f64b370…`/`a13bea2a…`/`c5eb79f2…`
    (`hyos_misys_service`, conf `int32` fix; `apply_module_again.sh` redoes the module's
    SELinux, `reflash_vendor.sh` packs and flashes vendor) and odm `e22adb19…` (swjpegencode on
    the watermark's port 0): the HyperOS camera app saves photos with the frame watermark
    (run `20261206T151800Z`). The init compiles the vendor CIL at boot (the precompiled policy's
    system hash differs), so `vendor_sepolicy.cil` changes need no precompile.
  - 06/12/2026 (root `AGENTS.md`, camera test follow-up): vendor `6fe3e36d…` and odm
    `d263e0da…` flashed by `out/micam-vendor/y2slte/reflash_both.sh` (vendor and odm together)
    with the video graphs and stream configuration, the accumulated settings (zoom, exposure,
    focus), the scaler layout check and `beautyVersion`. A rebuilt service binary cannot be
    bind-mounted from `/data` (nosuid: init's exec is denied), only libraries and configuration
    files; a new service needs an image. Device test pending.
  - 06/12/2026, owner's test of that image: zoom works up to 8x, 0.6x dead, video blurred
    without options. Bind-mount test (root `AGENTS.md`, video preview entry): with the new
    `libmialgoengine_custom.so`, `hyos_micam.conf` and regenerated rearsimplevideo/simplepreview
    graphs the video preview runs with the 1080/30 options; recording stops after ~3 s. On the
    device, bind mounts are done by scripts run with `su --mount-master -c "sh script"`
    (inline quoting through `adb shell` ran the commands as shell); a file once bound cannot be
    overwritten by `adb push`, so each test pushes a new name. The bind mounts stay until a
    reboot.
  - Restore: `fastboot flash vendor_a/odm_a` with the backup images from fastbootd.
  - 06/12/2026, recording (root `AGENTS.md`, video recording entry): vendor `81467ea6…` then
    `4aee346c…` (odm `a888e5f3…` unchanged) flashed by `reflash_both.sh`, with the new mapper
    copied into the work tree. The HyperOS camera app records 720p HEVC (`VID_20261206_165503`,
    run `20261206T195443Z-rec-nv12m`). Device notes: `input tap` needs
    `persist.security.adbinput=1` (it was empty after a reflash and was set again on the device before the test); the
    KernelSU `su` domain cannot relabel a file to `hal_camera_default_exec`, so only libraries
    and configuration files can be bind-mounted; stacking a second bind mount on a busy library
    works (umount fails with EBUSY); `pkill -f` with the target's name inside an `su -c` string
    kills the `su` shell itself (use `kill $(pidof …)`); stream the logcat to a file during a
    test, the core overflows the ring.
  - 06/12/2026, 60 fps video (root `AGENTS.md`, 60 fps video entry): bind mounts of
    `libmicamera_adapter.so` (`vendor_file`, pushed as `adapter_fps60.so`: a file already
    relabeled in `/data/local/tmp/hyos-graphs` cannot be overwritten by `adb push`, push under a
    new name) and `hyos_micam.conf` (`vendor_configs_file`). The app offers 1080 60 and records
    1080p60 (`VID_20261206_171310`, run `20261206T201243Z-fps60`). Gone after a reboot until the
    next vendor image.
  - 06/12/2026, 60 fps drops (same entry): adapter bound as `adapter_fps60b.so`; 3.5 minutes of
    60 fps video preview without a drop (before: one about every minute). Run logs in
    `20261206T201243Z-fps60/logcat3.txt` (drops) and `logcat4.txt` (fixed).
- 06/12/2026, camera blobs: the Xiaomi camera files now come from the `blobs/rodin` recipe
  (`scripts/blobs.sh`, `docs/blobs.md`), fetched into out/blobs/rodin. GitHub Actions does it by
  default, so the 10 GB rodin ROM is not downloaded on the PC; `--local` does it on this machine.
  Before, they were read from a full rodin extraction. The stack built from the blobs is identical
  to the earlier one. The image records the source in `/vendor/etc/hyos_micam/rodin-blob.conf`.
- 06/12/2026: 0.2.9 published (latest), with the Xiaomi camera enabled; full + incremental from 0.2.8. Installed through the Updater on 07/12; the owner reports it working well.
