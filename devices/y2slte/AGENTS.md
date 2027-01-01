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
- `SHARED_DEVICES=y2s` (20/12/2026): the ROM built here also serves the S20+ 5G (docs/porting.md);
- the kernel fragment (`y2slte.config`; `CONFIG_MODEL_Y2SLTE` only selects the overlays), its own DTBO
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
- 08/12/2026, CPU `hwproc` (MFNR) for the MIVI photos:
  - Our own `com.xiaomi.plugin.hwproc` (`modules/exynos990/micam_adapter/plugins/hwproc`) merges
    the six YUV frames of a photo: sharpest frame as the reference, tile alignment, ghost
    rejection. It replaces rodin's MediaTek one.
  - Built, and its host test passes (+5.8 dB on a synthetic burst). The stack installs it and keeps
    the MFNR node of the photo graphs.
  - Tested on the phone the same day (bind-mount kit):
    - six frames per call, merged in 340–560 ms;
    - much less noise in low light, no ghost;
    - rear, front and 0.6x photos saved through it.
  - Fixed the same day:
    - a graph rewrite bug that saved the first rear photo as raw YUV;
    - swapped colors (red and blue): the plugin swapped the chroma for NV21 output ports; it now
      keeps the input order;
    - an existing bug that lost every full-size front photo: the adapter copied the Samsung
      conflicting camera ids, which blocked MIVI mock camera 3.
  - Not in an image yet. Zoom past 8x still pending.
  - See the root `AGENTS.md` and `docs/micam-adapter.md`.
- 08/12/2026, zoom through the Samsung seamless zoom camera 20:
  - Our own fusion pass-through plugins (`modules/exynos990/camera/fusion`) and the adapter's new
    `params` line (Samsung `set_parameters` extension) make camera 20 stream through the MIVI
    adapter's session probe (kit only).
  - The HAL picks ultra wide, wide or tele by the Samsung zoom ratio and crops up to 8x.
  - Tested on the phone at 30 fps with no buffer errors from 0.6x to 20x (the crop caps at 8x),
    with `aeTargetFpsRange` fixed at 30. Otherwise `PIPE_SYNC` drops 1 frame in 6 when one sensor
    falls to 25 fps.
  - Not in MIVI or an image yet.
  - Past 8x the same day: the adapter exports the requested Samsung ratio
    (`hyos_micam_fusion_zoom`) and the plugin crops the rest with libyuv. Tested at zoom 15 and
    30 (plugin 1.88x and 3.75x over the ISP 8x), 330 frames each at 30 fps, 11-16 ms per frame.
  - See the root `AGENTS.md` and `docs/camera-hyperos.md`.
- 08/12/2026, RAW for the Xiaomi ArcSoft RAW plugins (offline):
  - The Samsung RAW16 of the wide camera has 10-bit values, GRBG, black already subtracted and
    white 1023. It is not shading-corrected (green corner/centre 0.37).
  - The HAL's noise profile and 1x1 shading map are placeholders. Logs in
    `out/logs/raw-20261208/`.
  - The plugins' metadata needs are mapped in `docs/micam-raw-plugins.md`.
  - The adapter declares the tags and puts the frame values in the results (built and host-tested,
    not run on this phone). The Samsung `colorTemperature` scale and the ISO → gain split are
    assumptions to check here.
  - Wide camera calibrated on this phone the same day:
    - black 0 (clipped);
    - lens shading corner gains R 1.84, G 1.79, B 1.86 (lamp through paper, 0° and 180°, radial
      fit), in `hyos_micam.conf` for Samsung 0 and 20;
    - noise S ≈ 1.7e-6 × ISO.
    - The PC screen does not work as a flat field (LCD viewing angle). Close the camera app
      before running the probe.
    - Tele (Samsung 52) calibrated too: GRBG, corner gains R 1.77, G 1.67, B 1.69.
    - Front (Samsung 1) calibrated, with the screen off (its light reached the paper). Its fall-off
      is asymmetric: green corners 1.66 on the left, 1.24 on the right. That is the camera's own,
      and the maps now keep the tilt common to 0° and 180°.
    - Ultra wide (Samsung 2) calibrated, with more paper (its ~120° field saw past one sheet).
      Its fall-off levels off at 55–66% in the outer half, so it uses the measured map rather
      than the radial fit. Green corners 1.55–1.90.
    - Camera 20 now adds the values of the lens that took each frame. The HAL names it in
      `samsung.android.control.runningPhysicalId` (`"0"` up to about 1.6x, then `"52"`), not in
      `activePhysicalId`. Tested in the kit: a 1 → 5 → 1 sweep switched wide → tele → wide maps at
      29.6 fps with no errors.
    - Raw2Yuv on the GPU (`docs/micam-raw2yuv.md`). OpenCL works on the Mali-G77 (`Mali-G77 r0p1`,
      vendor `libOpenCL.so`). A 12 MP RAW develops in 34–37 ms warm, against 281–286 ms on 8 CPU
      threads, with outputs within 1 level. Run as root through the kit's vendor overlay. The
      camera service's SELinux access to the GPU is not checked yet.
    - Its colours match the Samsung ISP's for the same frame. The ISP has more contrast and a
      radial tone (centre darker, corners brighter than ours after a matched global curve).
- 09/12/2026, auto super night in the photo mode (kit binds, logs `out/raw-dev/night6`…`night18`):
  - A dark scene in the photo mode now takes a 6-frame RAW16 burst through the ArcSoft super
    night plugin, our Raw2Yuv on the Mali-G77 (42–254 ms) and the software JPEG encoder: JPEG
    saved (197 KB). A bright scene still goes through MFNR (6 MB JPEG).
  - The ArcSoft plugin fails its OpenCL build (`ARC_TFRSN_Process` −45) and passes one frame
    through: no fusion yet. No filter or watermark on the night photo.
  - The kit used Samsung 0 as the main camera (`night 0 1500 2000 6`); binding the conf with the
    camera 20 mapping hung the phone earlier.
  - Restart the provider with `kill $(pidof hyos_micam_service)`; `pgrep -f camera.provider`
    matches the shell itself. Tap the shutter (720,2784): the volume key is ignored while the
    filter menu is open.
  - ArcSoft follow-up (logs `night23`…`night28`, kit-only copies, all unmounted afterwards): the
    −61 is a size-0 import because `libarc.ion.so` asks for the MediaTek `mtk_mm` heap, missing
    here; with the heap renamed `system` the imports pass. Then three AI stages are MediaTek NPU
    only (scene segmentation, scene detection, RGB denoise): with the first two skipped the shot
    completes, `RawNightHDR_RGB_Run` returns 1001 and the output RAW is all zeros.
  - Kit note: binds under `/odm/lib64` propagate to `odmlib/` and stack; unmount every listed
    mount point until none remain (`n23off.sh` left the copies mounted).
- 09/12/2026, NPU (read-only check, nothing run): the NPU stack is present and usable here —
  `CONFIG_EXYNOS_NPU=y`, `/dev/vertex10` (`npu_device`, `hal_camera_default` allowed), Samsung
  EDEN 1.6.2x with an on-device compiler for `.tflite`, `eden_runtime` and NNAPI `eden-drv`
  services, `ro.vendor.eden.devices=CPU1_GPU1_NPU2`. `eden_probe` is built
  (`out/npu/eden_probe`, models in `out/npu/models`) and waits for the phone; run it with
  `modules/exynos990/npu/eden_run.sh` (`docs/npu-eden.md`). Check first that the `eden_runtime`
  service runs on 0.2.9.
- 09/12/2026, NPU first run (0.2.9): `eden_runtime` and `eden-drv` run, NNAPI `eden-drv` 1.0–1.3
  registered. Through `eden_run.sh` the Samsung NFD model runs on the NPU in ~7 ms; plain
  TFLite models are sent to the GPU by the C API (and refused there), so the NPU route for open
  models is NNAPI (`eden-drv`), not tested yet (`docs/npu-eden.md`). Running `libeden_nn.so`
  outside the vendor namespace fails (`libGLES_mali.so`).
- 09/12/2026, ArcSoft super night with a pass-through Neuron runtime (kit only): with the sky
  segmentation skipped, `RawNightHDR_RGB_Run` returns 0 and the photo is saved (10.8 MB JPEG,
  very dark: luma mean 5.9/255); with it, the camera service dies on an ArcSoft null pointer.
  Mounts removed afterwards (unmount the stacked `odmlib/` binds too). `docs/micam-raw-plugins.md`.
- 09/12/2026, ArcSoft super night rounds n31–n33 (kit): RAW rescaled to 14-bit and the metadata
  (gains, bayer, white, colour matrix 0x910000ba) fed; the output stays a fixed near-zero
  pattern. The version-patched ArcSoft GPU kernels zero their buffers on the Mali-G77
  (`cl_knltest`): path closed. Unmounting note: the adapter binds stack (n2/n3/n4 are different
  files); `umount -l` on a propagated copy also drops the `/vendor` layer, so re-bind the wanted
  top afterwards. Device left on adapter `3b587f41`.
- 09/12/2026, our own RAW16 burst merge (kit n40/n41): the super night node runs our hwproc
  (`rawmerge.cpp`). It merged a 6-frame dark burst in 436 ms, the noise σ went from 12.1 to
  4.8 DN, and the JPEG was saved. The night RAW is very dark (12–18 DN of 1023). Kit still
  mounted: `odmlib` hwproc `db0a18a1`, with the old one in `hwproc_before_n40.so`, and
  `n40_*.json` graph binds.
- 09/12/2026, night exposure and development gain (kit n42/n43):
  - `nightexp 0 4 200 3200` puts the night burst frames on manual exposure (200 ms, ISO 3200
    from a 60 ms/ISO ~3200 preview), and Raw2Yuv adds an automatic development gain.
  - In n42 the first burst frame still had the preview exposure and became the reference. Fix:
    the merge now leaves out frames at another exposure.
  - n43: 6 frames merged (weight 0.96), noise σ from 15.7 to 6.7 DN, gain 3.80, luma mean 100.
    The owner judged it good.
  - The 200 ms frames show handheld blur.
  - Kit: adapter `14a41279`, conf `hyos_micam_n42.conf`, hwproc `c9fab467`.
- 10/12/2026, RAW super resolution first device photo (kit n46): a 2x photo
  (`IMG_20261210_053735`) went through `rawsr` (6 of 6 frames, 3.4 s) and the OpenCL
  development, but the policy chose the RAW HDR photographer: the kit conf line `hdr 0 6 -16 ...`
  makes the adapter report `hdrDetected` on every preview frame, so the app takes an HDR capture
  (frames at -1.6 EV) even with the HDR button off. Numeric checks of the dumps
  (`/mnt/wsl/hyos-out/raw-dev/sr1/`): OpenCL equals the CPU development, no tile seams, green
  imbalance halved, no double crop (the graph after Raw2Yuv is only swjpeg). The owner found the
  photo "strange" (what exactly is still to be asked). Next: conf n47 without the `hdr` line.
- 10/12/2026, battery check (`/mnt/wsl/hyos-out/diagnostics/battery-20261210/`): the learned
  capacity is 3683 of 4500 mAh; under light load the cell fell to 3.26–3.43 V at 11–6 %, with
  SMPL_WARN interrupts, and the gauge dropped 1 % every 30 s from 10 % down (a resync, not a real
  drain); at 1 % charging the cell read 3.70 V. Slow UI: battery saver on 93 % of the time, the
  SMPL CPU limit and the HyperOS ultra saver at 0 %. Mobile radio was 31 % of the drain (LTE very
  poor 21 % of the time). The phone rebooted when the camera opened at 1 %.
- 10/12/2026, rear portrait started (`docs/micam-portrait.md`): host-only renderer
  `plugins/bokeh` with its test; the ToF camera (4) is the planned depth source, its
  characteristics and 0+4 concurrency still to be read on the device. Ultra wide 0.6x works
  again (owner).
- 10/12/2026, nezha portrait bridge and calibration format (`docs/micam-portrait.md`): the
  service exports the 16 nezha symbols rodin lacks (`service/nezha_compat.cpp`, built, not on
  the device); nezha's `capdepth` asks the platform adapter for the dual calibration, stored in
  XOR-obfuscated `com.xiaomi.dcal.*` files (OpenCV stereo layout decoded). The S20+ per-unit
  dual calibration still has to be read from the device.
- 10/12/2026, rear portrait adaptation for the device test (`docs/micam-portrait.md`, "Adaptation"):
  logical camera 61 (role 61, Samsung wide 0 master as physical 100 + ultra wide 2 slave as
  physical 2) opened as two Samsung sessions; our nezha-layout adapter on
  `/odm/lib64/libhyos_nezha.so` (renamed on 11/12, see below) gives capdepth the dual calibration (nezha's wide/ultra wide
  golden for now: wrong geometry for the S20+); nezha's capdepth/capbokeh and their libraries
  (`blobs/nezha`) in the stack with our YUV portrait photo graph, a slave YUV ZSL stream and
  two-frame role 61 formats. Built, stack and kit assembled; nothing run on the device. Test:
  `bash scripts/micam_test_kit.sh y2slte run --cameras "61:2"`, then `--app` with the portrait
  mode.
- 11/12/2026, first portrait kit run (`test-logs/20261211T003349Z`): the probe on `61:2` passed,
  60/60 frames at 26.1 fps with the Samsung wide 0 and the ultra wide 2 streaming together
  (54 slave buffers back), no errors or tombstones. The ultra wide's physical id is 2: in
  `camera 2 21`, 21 is the role. A first run failed to link the probe: the nezha-layout library
  on `/odm/lib64/libmicamera_adapter.so` shadowed the main adapter (the vendor linker searches
  `/odm/lib64` first); it is now `/odm/lib64/libhyos_nezha.so` and the stack rewrites the path in
  nezha's capdepth and libmetatagwrapper. The probe on camera 0 (seamless zoom 20) fails at its
  first request without a display preview stream, as before. Next: `--app` and the portrait mode.
- 11/12/2026, portrait app test: a first 180 s `--app` run was stopped early at the user's request
  (`test-logs/20261211T003825Z`). The kit gained `--detach` (the run goes on by itself on the
  phone through setsid, no adb session needed) and `collect [--stop]` (a `stop` file ends the app
  run, then the logs are pulled); a detached 1800 s `--app` run was started for the portrait
  mode in the camera app. The phone froze when the app opened the rear camera
  (`test-logs/20261211T004528Z`): the app opens framework camera 0 (seamless zoom Samsung 20),
  whose first request failed with `m_previewHandle is NULL` (HAL in ERROR, -19 on every
  request, buffers refused); the phone was also out of memory (lmkd killing apps, kswapd busy).
  Cause: re-preparing the kit for the portrait test dropped our fusion pass-through plugins
  (`libtriple*_interface.so`, copied into the kit by hand since 08/12). `micam_test_kit.sh
  prepare` now installs them from `out/camera-fusion/<device>/` (warning when missing); they were
  added to the current kit. Portrait not tested yet.
- 11/12/2026, first portrait app run (detached, `test-logs/20261211T005502Z`, with the fusion
  plugins back in the kit): the rear camera previews again (~30 fps). The app's portrait mode
  (module 171) asked for `setBokehRoleId 61`, but cameraserver listed only 5 devices
  (`[0, 1, 2, 3, 4]`: our 3 single cameras plus the 2 MIVI mocks), so the logical camera 61 the
  adapter hands over never reached the framework and the app fell back to camera 0 (role 0,
  `applyDualBokeh: false`). Its portrait photo (HDR burst, still capture sent as preview) made the
  Samsung HAL abort (`ASSERT(m_captureStreamThreadFunc): reprocessing fail!!! pipeId 209`), which
  killed the service (exit 134) and the app got error 4. Next: find where the MIVI core drops the
  logical camera from its list, and the reprocessing assert on camera 20 in module 171.
- 11/12/2026, why camera 61 was dropped: the MIVI core's `CameraManager::initialize` opens
  `getDeviceInterface` for ids 0 to the camera count minus one (0..3 with our 4 cameras), not the
  ids of `getCameraIdList`; it logged `getDeviceInterface error for camera device 3` and never
  asked for 61. `hyos_micam.conf` now has `logical 3 61 0 2` (framework id 3, Xiaomi role 61), the
  adapter logs an error for any framework id past the count, the probe entry is `3:2`. Adapter
  rebuilt (host tests passed) and kit re-prepared (fusion plugins included by `prepare`); not
  run on the device yet.
- 11/12/2026, camera 3 runs (`test-logs/20261211T010316Z`, `20261211T011138Z`): camera 3 opened;
  the core aborted on missing `xiaomi.camera.bokehinfo.*` static tags (master/slave ids and
  optimal sizes), now declared in `hyos_micam.conf` (master 0, slave 2) with the adapter mapping
  Samsung 0 to physical 0 through camera 20. Then the session configured, but the preview was
  black (preview requests carried only the ZSL streams; `micam_stack.sh` now puts ZSL first in
  DualBokeh, not tested) and leaving portrait crashed in nezha's capbokeh: nezha plugins have a
  different vtable and `ImageParams` layout than rodin's engine (slot map in
  `docs/micam-portrait.md`). Next: a rodin-ABI wrapper for capbokeh/capdepth, or graphs without
  the bokeh nodes to test the preview first.
- 11/12/2026, portrait plugins with rodin's ABI (path A, chosen by the owner): our
  `capbokeh` calls nezha's `libmiphone_capture_bokeh.so` through its reverse-engineered C API,
  and a stand-in `capdepth` writes an empty depth packet (no blur yet; nezha's depth API is the
  next step). Built, audited and packed in the kit; not run on the device. Details in
  `docs/micam-portrait.md`.
- 11/12/2026, portrait run 4 (`20261211T082534Z`, our capbokeh/capdepth): blurred preview in
  portrait. The policy's dual camera preview lookup only handles MediaTek formats (0x1000, 8222,
  Y8), so our YUV realtime streams were never chosen; `micam_stack.sh` now patches the 8222
  compare in `libmicamera_hal_policy.so` to 35 and puts the realtime streams first. Kit
  re-prepared, not run yet. Details in `docs/micam-portrait.md`.
- 11/12/2026, portrait run 5 (`20261211T084431Z`): live portrait preview; the photo stalled
  because the photographers took the same (realtime) streams as the preview. The DualBokeh
  realtime streams and role 61's preview format are now NV21 (17) and the policy patch compares
  17; ZSL and photos stay 35. Kit re-prepared, not run yet.
- 11/12/2026, portrait run 6 (`20261211T084849Z`): the Samsung HAL refused NV21 internal streams
  with CPU usage; the adapter now configures them as YCbCr_420_888 and reports NV21 back.
  Rebuilt, kit re-prepared, not run yet.
- 11/12/2026, portrait run 7 (`20261211T085400Z`): live portrait preview; the photo reached the
  engine but our graph read source port 3 while the MFNR bokeh photographer sends to port 4;
  graph fixed (port 4), kit re-prepared, not run yet.

- 11/12/2026: read-only memory check for the portrait mode (docs/micam-portrait.md, "Camera memory on the
  Samsung side"): the 559.9 MiB `camera_heap` is a fixed carveout only on 12 GB devices (this y2slte has 8 GB, so it stays a recyclable RBIN heap, corrected after run 9); the Samsung HAL fills it with
  its reserved buffers and falls back to normal ION, so run 7's 64 `Out of memory` lines are handled fallbacks,
  not the photo stall. Device confirmation (dmesg/debugfs) pending; 8 gralloc allocation failures unexplained.
- 11/12/2026, run 8 (20261211T214217Z): first portrait photo saved through capbokeh and swjpegencode (no blur yet),
  colors swapped because the photo reads ZSL frames from preview requests, which the adapter did not swap to NV12.
  Adapter fix (portrait ZSL streams swapped on every frame) built and in the kit, not yet run.
- 11/12/2026, run 9 (live logcat test-logs/live-20261211T214853Z, tombstone_40): the camera dropped after a few
  minutes: the MIVI core aborted on a null master realtime buffer (`buildInputPreviewFrame`, vndFrame 64) with its
  thread pool backed up, while the adapter swapped every portrait ZSL frame on the result thread. Replaced by:
  portrait ZSL frames left NV21 (`keepNv21`) and capbokeh swapping its main input once per photo. Built, in the kit,
  not yet run. The core loads `mivivendorstreamconfig_8g.json` here (sysTotalRam 7,774,564,352).
- 11/12/2026, run 10: the phone reset while the portrait mode was opening. Samsung reset reason `WPON` (read as
  a hardware watchdog reset); last_kmsg ends in normal battery/panel lines with no panic; the kit's logcat ended
  6 s after the camera opened (the rest was still in the page cache). Cause unknown; logs in
  test-logs/reboot-20261211T215654Z. The kit's device script now syncs every 2 s (load_test_device.sh); run 11
  started to see if it repeats.
- 11/12/2026, run 11 (20261211T220001Z): no reset; portrait photos stopped before capdepth, waiting on a
  SourceBuffer1 input that never gets frames (both cameras' frames arrive on SourceBuffer0:4). Graph fixed, run 12
  started. Run 8's "photo through capbokeh" was wrong: capbokeh has never processed a request yet.
- 11/12/2026, run 12 (20261211T220801Z): first portrait photo through the whole graph (capdepth stand-in,
  capbokeh, both JPEG encoders), no crash or reset; the saved file is the 1440x1080 quickview (full size needs
  IBGService, port module only).
- 11/12/2026: capdepth now calls nezha's `libmiphone_capture_depth.so` (JSON API decoded, nlohmann json v3.11.2
  pinned; docs/micam-portrait.md). Run 13 (20261211T225146Z) never reached portrait (camera opened from the lock
  screen, closed at unlock). Run 14 (20261211T230228Z): PreLaunch and Launch passed, Process returned 1103300
  because `/odm/etc/camera/dualcam_capture_calib.minn` was missing; photos saved without blur, no crash. The kit
  now carries the nezha `dualcam_capture_*` models and two OpenCL caches; run 15 started.
- 12/12/2026, run 16 (20261212T001350Z): the nezha depth library works on the device (Process 0 in 82-89 ms,
  ~0.48 MB depth packet). The bokeh library failed for missing `headseg_1536_trimap.minn` and `norm_circle.bin`,
  and the service crashed at session close because capbokeh called PreDestory before Destory (nezha does the
  reverse). Both fixed in the kit (bokeh assets added, destroy order swapped); run 17 started.
- 12/12/2026, runs 17 to 24: session close fixed (run 17). The bokeh matting model is QNN-only (HTP DLC), so the
  kit sets `isModelLaunch` 0. The depth packet is a tagged, encoded container (`MCBOKEHSOT`, `MCBOKEHINTF`, ...;
  read from the decrypted library data copied from the kit service, run 21). capbokeh now passes the depth plane
  152 bytes in, as nezha does, and in run 24 the nezha bokeh library returned 0 on both portrait photos (no crash).
  Whether the render blurs is checked in run 25 (luma diff log); full-size photo still needs IBGService.
- 12/12/2026, runs 25 and 26: no blur (luma unchanged). The depth library zeroed its output ("distance overflow",
  capdepth sends `af_code=0`), so the bokeh skipped (`DepthTriggered: 0`). With the library's debug switch
  `persist.vendor.camera.capturebokeh.ignoredistance=1` (set as root on this unit, persist, to be reset) the
  stereo depth runs and fails: its models load through QNN's `libQnnHtp.so` (Hexagon DSP). Run 27 (kit only,
  model platform values 0) changed nothing for the models (the backend is in the `.minn` files); run 28 installs
  nezha's `libQnnCpu.so` as `libQnnHtp.so`. Run 28: that backend loads but refuses the SoC
  (`QNN_BACKEND_ERROR_UNSUPPORTED_PLATFORM`, it checks `soc0/soc_id` and `ro.board.platform`); not worked around.
  nezha's stereo depth and matting are Qualcomm-only; a depth source of our own is needed. Details in
  `docs/micam-portrait.md`. 12/12/2026: the owner paused the portrait mode here (pipeline complete, no blur;
  options kept: our own stereo depth on the Mali, or an open depth/segmentation model on the GPU/NPU).
- 12/12/2026, camera 20 zoom in the HyperOS camera app (kit only, not in an image): the preview jumped while
  zooming and looked like ~30x past 8x, because the fusion plugin and the MIVI service scaler both cropped the
  zoom past the HAL's 8x (the plugin with the last request's ratio over an older frame's). The plugin is now a
  pass-through copy; the scaler's per-request crop is the only one (`modules/exynos990/camera/fusion/fusion_plugin.cpp`).
  The app also closed: the scaler's `/proc/self/maps` lookup sometimes found nothing and the announced layout
  (stride 1472) wrote past the app's buffer; it now reads again and falls back to the DMA-BUF size
  (`modules/exynos990/micam_adapter/service/scaler.cpp`). Kit-only switch `fusion.nocrop` added to
  `hyos_micam_fusion_crop` (confirmed the HAL stops at 8x). Owner test: 1x to 16x matches the number on screen,
  no jumps, no crash. One earlier run froze the whole SoC (reset reason WPON) at ~2.9x during a lens switch;
  cause not found. Lens switches still shift the framing (no alignment). Details in `docs/camera-hyperos.md`.
- 13/12/2026, double tap to wake lost again with `0025` (0.2.9): taps reach the chip (LP dump) but no gesture
  or interrupt; driver state clean; live tests (aot/fod toggles, HAL command replay, chip power cycle) did not
  fix it. A read-only monitor (`/data/local/tmp/hyos-d2tw/` on the unit) ran ~15 h: presses flagged `04` in
  the LP dump `data4` low byte are always ignored, `00` presses always make the gesture; the `04` failures
  match the chip's own charger mode (`TSP CHARGER MODE:1`, USB cable to the PC), with exceptions. Hypothesis
  (charger noise), weakened the same evening: with the cable and charger mode on, double tap worked (`00`
  presses). Cause of the `04` flag unknown; no code change. Details in `docs/d2tw-aod-samsung.md`.
- 13/12/2026, HyperOS "Cast" (Miracast, issue #1) with our own Wi-Fi Display session service, test kit
  (`/data/local/tmp/hyos-wfd/wfdkit.sh`, not in an image): RTSP M1–M7 with the Windows "Wireless Display"
  receiver, video track and capture surface, frames as RGBA DMA-BUFs. With the MFC encoder and MPEG-TS/RTP the
  PC showed the phone's screen with the right colors (portrait screen pillarboxed in the 1920x1080 stream, as on
  any phone). Then 1080p60 constrained high at 12 Mbit/s with the PAT/PMT/PCR keep-alive: ~4 min without an IDR
  request from the PC (before: one every ~10 s). Two stops seen: Spotify opening (it asks for the default media
  route, which disconnects the Wi-Fi display; app behavior) and one Wi-Fi Direct link drop at 21:47 after a
  313 KB IDR burst (cause open). The kit mounted debugfs once to read the MFC log (gone at reboot). Audio
  (the `wfd` HAL module) waits for an image. Details in `docs/wifi-display.md`.
- 14/12/2026, Wi-Fi Display from an image, then audio: vendor and system_ext built from the tree (private release
  keys; the vendor also carries the camera changes that had only been tested through the kit) were written to
  `vendor_b`/`system_ext_b` from OrangeFox with `dd` (its fastbootd sees metadata slot 0 only; procedure in
  `docs/wifi-display.md`), each partition read back and checked; backups of the 0.2.9 images in
  `out/backup/wfd-test-20261213/`. Booted: the session service runs from init in `hyos_wfd`, the `wfd` audio module
  loads in the audio policy, wfdservice64 starts with the completed seccomp (no SIGSYS) once
  `vendor.wfdservice64` is set (the vendor rc setprop is denied to vendor_init; moved to system_ext, not yet in an
  image). Audio: the sound stayed on the phone until the service announced the audio track and sent `AudioEvent
  AudioProxyOpened`; with that the media output moves to the WFD proxy and, with the service in `hyos_wfd`, the owner
  heard the sound on the Windows receiver. That service binary only runs bind-mounted over the vendor one (gone at
  reboot): the image still has the version without the audio events. `super` has ~4 MB free and 1.6 GB of leftover
  `*-cow` partitions.
- 14/12/2026, final WFD test images: vendor (WFD service with the audio events, b05266af) and system_ext (rc
  that sets `vendor.wfdservice64=enable` after boot) written to `vendor_b`/`system_ext_b` from OrangeFox the same
  way, both partitions read back and checked. After reboot: wfdservice64 starts by itself (no vendor_init denial,
  no SIGSYS) and the service runs from `/vendor` in `hyos_wfd`, no bind mount.
- 14/12/2026, owner test with those images: the cast plays its sound on the Windows receiver (video and audio from
  the image, no test setup).

## 14/12/2026 — Rebuilt ShitBootloader loader on the device

- The `boot` partition now holds the 06/12 `loader.img` with only `/init` replaced by the
  ShitBootloader 0.3.0 rebuilt from the session log (`5288259a…`; files and the previous boot
  `e4248510…` in `out/diagnostics/sbl-rebuilt-test-20261214/`, the previous boot also in prism
  `/hyos990-boot/boot_sbltest_prev.img`). Two boots through kexec of slot `_b`, kernel trial started
  and passed; HyperOS 0.2.9 boots. The slot images still carry the old SBL. Details in the
  ShitBootloader AGENTS.md.

## 14/12/2026 — Slow phone and dead rear camera: camera buffer leak, missing fusion plugins

- Owner report: very slow, camera app did not open (rear camera). Logs collected read-only in
  `out/diagnostics/slow-camera-20261214/` (logcat of all buffers, dmesg, top, meminfo, dumpsys
  media.camera, ANR/traces, loader logs, dma-buf per process).
- The 20:30 restart was a userspace reboot (`reboot,0,23247` from init), not a hard reset.
- `hyos_micam_service` held 2.1 GB of camera buffers with no camera open (ION 3.0 GB, kswapd 45%):
  requests failing in the HAL never gave the core's buffers back. Rear camera 0 (Samsung camera 20)
  failed every request because the image has no fusion plugins (the kit had them until its last
  prepare). Fixes in the adapter and the camera build (root AGENTS.md, same date).
- Done on the device with the owner's approval: `ctl.restart vendor.camera.provider` (ION 3.0 →
  0.9 GB, MemAvailable 1.1 → 3.1 GB), then a temporary overlay over `/vendor/lib64`
  (`/data/local/tmp/hyos-micam-fix/lib64`: fixed adapter and both fusion plugins). Rear camera
  works again (secure camera over the lock screen, six sessions with frames), no buffer left
  behind. The overlay goes away at the next reboot: the rear camera and the leak come back until an
  image with the fixes is installed.
- 15/12/2026: 0.3.0 published (latest; full + incremental from 0.2.9) with the camera fixes above;
  not installed on the unit yet (it still runs 0.2.9 with the temporary overlay until the next reboot).

## 15/12/2026 — Hard reboots are thermal trips: CPU thermal zones read a fixed 10 °C

- The owner tried the 0.3.0 update and the phone hard-rebooted during it; it still runs 0.2.9 on `_b`
  (update_engine: payload fully downloaded, apply at operation 3643 near the end of the payload,
  `resumed-update-failures=1`). Logs (read-only) in `out/diagnostics/ota-hardreboot-20261215/`.
- Resets kept by the loader (`/cache/shitbootloader/logs/*/last_kmsg`): 14/12 17:07 `WTSR` with
  S-Boot `[TMU:0] 88 [TMU:1] 89 TMU TRIP & PSHOLD low Detected`; 15/12 00:34 kernel panic
  `[SW Trip] Memory temperature is too high` in `art_exec` (OTA postinstall dexopt), TMU 90/90;
  15/12 06:00 `WTSR`, TMU 90/92 and `TMU TRIP & PSHOLD low`. The 14/12 20:30 restart was a normal
  reboot (TMU 58). So the "spontaneous hard reboots" are the SoC's hardware thermal trip.
- Cause found: the BIG, MID, LITTLE, ISP and NPU thermal zones read a constant 10000 (20 samples,
  load ~16), only G3D reads real values (52-62 °C); the Pixel thermal HAL and the kernel governors
  therefore never throttle the CPU. The values come from the APM firmware over ACPM IPC
  (`exynos_tmu_v2.c`, `exynos_acpm_tmu_set_read_temp`). Suspect, not proven: every boot since 01/12
  goes through the ShitBootloader kexec, and the ACPM TMU state set up by the loader kernel may not
  survive the second kernel's init (G3D shows the IPC itself works). No earlier reading of these
  zones was kept to compare.
- No device change made. Next: confirm the cause (an emul_temp reset on one zone, or a boot of the
  loader kernel alone), then fix in the kernel; until then a CPU frequency cap avoids the trips.
- 15-16/12/2026, follow-up (logs in the same directory): the update had finished before the trips;
  after a restart the phone runs 0.3.0 on `_a` (merge done). The kexec suspicion is disproved: in
  OrangeFox (direct S-Boot boot) the six zones read 51-62 °C, and after the kexec boot of 0.3.0 they
  read real values too (88 °C right after boot). Forcing emul_temp 50 °C on BIG did not change its
  reading while stuck, and the ACPM IPC log (`debugfs exynos-thermal/log_print`) showed the firmware
  itself returning 0x0a for every CPU sensor (one G3D sensor real), so the sensors stop inside the
  APM firmware some time after boot. A detached read-only logger (`/data/local/tmp/tlog.sh`, output in
  `/data/local/tmp/hyos-thermal/`, saves dmesg/logcat when BIG/MID/LITTLE read 10 °C) ran 6.6 h
  overnight without a stuck reading (no suspend either), and 40 s of rear camera did not trigger it
  (55 → 82 → 53 °C). Both stuck observations were on 0.2.9 after camera use with the memory leak;
  trigger still unknown. The logger keeps running until the next reboot.

## 16/12/2026 — Thermal stuck after suspend (cause), boost test, Dolby crash loop

- The thermal logger caught the stuck sensors at 08:16: the first deep suspend (uptime 34618) left
  every zone at 10 C ("exynos_tmu_resume: thermal zone N temp 10 stat 1") for good; the night before
  the phone never suspended (USB), so it stayed fine. Logs: `out/diagnostics/ota-hardreboot-20261215/
  stuck-20261216/`. Fix: kernel patch 0026 (root AGENTS.md).
- GPU during the owner's stutter gestures (control center, leaving Spotify): 72% of the samples at
  156 MHz, 21% at the 377 MHz touch floor, class floors active 3% (`out/diagnostics/gpu-boost-20261216`).
  Fix: kernel patch 0027. The GPU DVFS device tree values equal the stock Samsung ones.
- Test kernel with 0026+0027 installed as `boot_a.img` on prism (backup `boot_a_prev_0027.img`),
  booted 20:58; the suspend test is with the owner.
- After that boot audio.service crash-looped in the Dolby library (wrapper restoring the saved state
  too early, root AGENTS.md); `state` was moved aside, then put back once the fixed wrapper was
  bind-mounted (`/data/local/tmp/hyos-dolby-fix`, gone at reboot). Owner: Dolby back and stable.
- 16/12/2026, suspend test of the first 0026 (re-init on resume): the zones still read 10 C after the
  first suspend ("still at the sensor minimum after resume" for every zone, stuck at 21:23). 0026 was
  rewritten to keep the TMU running across suspend (no suspend IPC); test kernel #29 (`boot_slot`
  `188f629b...`) installed as `boot_a.img`, booted with `suspend_ipc=N`; the fixed Dolby wrapper was
  bind-mounted again after the reboot. Suspend test pending.

## 17/12/2026 — The stuck thermal sensors come from the ShitBootloader kexec

- Suspend test of kernel #29 (0026 keeping the TMU running, no suspend IPC): the zones still stuck at
  10 C after the first deep suspend (22:17), G3D included. So 0026 does not help in any form.
- Direct boot test (owner's approval): the loader was saved to prism (`boot_loader_before_direct.img`,
  `65e6dada...`) and the 0.3.0 real kernel (`a780f5eb...`, #26, no 0026/0027) written to `boot`;
  it booted without kexec (no `sbl.kexec`). Forced deep suspends (`echo mem > /sys/power/state` with an
  RTC wake alarm, USB connected; one cycle, then three in a row): the resume read 10 C once, then every
  zone came back to real values each time (73 -> 53, 55 -> 51, 51 -> 46 C), and 1h46 of uptime with
  real sleeps logged no stuck reading. The same kernel through the kexec stays stuck after the first
  suspend: the kexec is the cause.
- Suspect: the loader kernel probes the TMU and registers the zones with the APM firmware before the
  kexec. Kernel patch 0028 (root AGENTS.md) makes the TMU driver refuse to probe in the loader kernel;
  loader image `c1f170cb...` built (out/diagnostics/loader-0028). Device test pending: restore
  `boot_a.img` to the 0.3.0 kernel, flash this loader to `boot`, force suspends. Until then the phone
  runs the 0.3.0 kernel directly from `boot` (no ShitBootloader), which keeps real thermal readings.
- 17/12/2026, 0028 tested (owner's approval): `boot_a.img` back to the 0.3.0 kernel (`a780f5eb...`), the
  loader with 0028 (`c1f170cb...`, also kept as prism `boot_loader_0028.img`) written to `boot`. Booted
  through the kexec (`sbl.kexec=1`, kernel #26); three forced deep suspends: every zone kept real readings
  after each resume (86 -> 63, 62 -> 49, 50 -> 46 C). Fixed. The phone keeps this loader; the fixed Dolby
  wrapper is bind-mounted until the next image.

## 17/12/2026 — D2TW: direct boot without the ShitBootloader rules the loader out

- Hypothesis tested: the loader kernel probes the `sec_ts` touch chip before the kexec (as it did with the
  TMU, fixed by `0028`), leaving it in a bad state after long idle periods.
- The owner flashed `boot_direct_0.3.0.img` (the 0.3.0 kernel straight in `boot`, no loader, no kexec) and
  used it with long idle periods: double tap to wake still fails after hours idle and is slow to wake, the
  owner felt it was even worse. The loader is not the cause.
- Remaining hypothesis: the `sec_ts` LPM path waits up to 500 ms for the system to resume and drops the
  gesture (`LPM: pm resume is not handled`); needs a kernel log captured right after a real failure (connect
  the cable before waking the screen another way). Not done yet.
- Before installing 0.3.1 the owner must flash `boot_loader_0028.img` back to `boot`.

## 18/12/2026 — Stutter: SurfaceFlinger on cores 0-5

- 0.3.1 installed (slot `_b`). Owner reported the old stutter (control center, leaving Spotify); same at FHD+ 120 Hz.
- Perfetto trace and frame stats in `out/diagnostics/lag-20261218/`: the SurfaceFlinger main thread is limited
  to cores 0-5 by the nezha `ro.miui.affinity.sfui`/`sfre` (A55 + A76 here) and waited 3.1 s for a CPU in 25 s.
- Live `taskset -p f0` (reverts at reboot): owner felt it much smoother, janky frames 11.6% -> 7.3%. Permanent fix:
  module `product/SurfaceFlinger core affinity` (root AGENTS.md), not built yet.

## 18/12/2026 — Memory pressure: UMMS spins, zram falls back to lzo-rle (live test)

- After 12 h: 1.2 GB available, 2.6 GB in zram, kswapd ~6 s per 25 s, 35.9 M major faults, 71 M direct reclaim scans,
  compact_stall 1.1 M. Logs in `out/diagnostics/lag-20261218/mem1.txt`.
- UMMS (`com.android.server.am.UnifiedMemoryManagementService`, miui-services.jar, enabled by the nezha
  `persist.sys.umms.v2=true`) aims to keep free memory above the kernel high watermark plus a margin (123 MB here; it
  followed the watermark to 193 MB when `watermark_scale_factor` was raised live to 100, which made things worse and was
  reverted). Every reclaim path writes Xiaomi kernel nodes that do not exist on this kernel (`/sys/kernel/mi_reclaim/event`,
  `/sys/kernel/mi_mtmr/{nomap,readahead}/reclaim`, `memcg .../uid_N/memory.xswapd.reclaim`), so nothing is freed and it
  retries every ~12 ms: 200-480 `umms_stat` runs per minute during use, ~100/s in the worst minute.
- Live test (owner's approval): `setprop persist.sys.umms.v2 false` + reboot; logcat "UnifiedMemoryManagementService
  disabled", no `umms_stat` lines. Right after boot there is no pressure (4.4 GB available), so the comparison needs hours
  of use; pending. Undo: `setprop persist.sys.umms.v2 true` and reboot.
- `drop_caches` is written often (`drop_pagecache` 60877 in 12 h; 12/min idle, up to 22/s during heavy use; 1112 during
  the boot after the UMMS change, none after). Not UMMS. SELinux allows only init, vold, installd (and KernelSU root);
  the kernel's "drop_caches:" message is suppressed (someone wrote bit 4) and early boot messages were already overwritten;
  no function tracer in this kernel. Writer still unknown; candidates: vold (Xiaomi ExtM flush has "Before/After
  drop_caches") and init property triggers (`sys.camera.mind.dropcache`, unset).
- zram: the vendor writes `lz4` to `comp_algorithm`, but the kernel has no `CONFIG_CRYPTO_LZ4`, so zram uses lzo-rle
  (slower decompression on every swap-in). Fix planned: `CONFIG_CRYPTO_LZ4=y` in the LineageOS kernel config.

## 18/12/2026 — Correction: /proc/vmstat names are shifted (no drop_caches writer)

- Test kernel #31 (0030 + a `drop_caches` diagnostics patch) installed as `boot_b.img` on prism (previous kept as
  `boot_b_prev_0031.img`, `73a904f0...`; new `63f862f1...`), owner's approval: booted, zram on `lz4`. The diagnostics
  logged no write while "drop_pagecache" kept rising.
- Cause: `vmstat_text` lacks the name of `NR_INDIRECTLY_RECLAIMABLE_BYTES` (still in `enum node_stat_item`), so every
  `/proc/vmstat` line from `nr_kernel_misc_reclaimable` on shows the counter before it. Checked by the sums
  (`compact_fail` + `compact_success` = 714 + 507 equals the value printed as `compact_daemon_wake`'s neighbour; the real
  compact_stall is the 714 printed as "compact_fail"). Fix: kernel patch `0032` (root AGENTS.md).
- What this corrects in the memory study above: there are no `drop_caches` writes ("drop_pagecache" was pgrotated);
  swap-ins were ~1.4 M pages in 12 h (printed as "pswpout"), not 31 M; direct reclaim scans 5.3 M against 71 M by kswapd;
  compaction stalls 714. The UMMS spinning comes from its own logs and stands. lmkd reads `pgscan_kswapd`/`pgscan_direct`
  from this file, so it got swapped values until 0032.
- `0031` (diagnostics) was dropped from the series; the zram `lz4` (0030) is confirmed on the device.

## 19/12/2026 — App stutter (Spotify player, TikTok after a while)

- Owner's report with the `0033` test kernel: control center better, Spotify's full-screen player and TikTok (after a
  long time) still stutter hard. Recorded with Perfetto and simpleperf (`out/diagnostics/app-lag-20261219`).
- SurfaceFlinger was runnable without a core for 6.5 s of 35 s and the app waited up to 340 ms for a buffer. HyperOS
  marks its main thread with level 10 through `/dev/xr_fbt`, which the first driver ignored (self mark): `0033` updated.
- ueventd used 5.6 s of cpu: every automatic brightness step sent a uevent. Kernel patch `0034`; the same 40
  brightness changes went from 77 uevents to 0.
- The Spotify main thread spent much of its time in the ART interpreter (`speed-profile` from the store profile);
  compiled with `cmd package compile -m speed` for the test (undo with `--reset`).
- Result with all of it (slot kernel #35, one boot): frames over 16 ms 293 of 1,239 to 54 of 1,419; table in
  `docs/hyperos-perf/thread-qos.md`. TikTok not recorded yet. Not in a release.
- Open: half of the system_server cpu is SensorService all the time; direct reclaim (1.8 s in 35 s before, 0.3 s after,
  on a fresh boot).

## 19/12/2026 — 0.3.2 installed through the Updater and published

- `./build.sh y2slte --from base --to images` (82 modules, `lz4hc,9`, timestamp 1797707090), full package 6.1 GB and
  incremental from 0.3.1 of 23.6 MB (first one with payload_packer patch 0005). payload_dumper rebuilt the 8 partitions
  from 0.3.1 identical to the build.
- Local test: manifest and incremental on the phone, served by the KernelSU busybox `httpd` on 127.0.0.1:8099,
  `ro.hyos.ota.manifest` set with `resetprop` until the reboot; installed by the owner in the Updater. update_engine:
  download, verification and postinstall `kSuccess`; `boot_a.img` equal to the build's `boot_slot.img`.
- First boot: 0.3.2 on `_a`, `Update state: none`, kernel #35, `/dev/xr_fbt` 0666 `migt_dev` and open in system_server,
  boosts 69 to 163 after three cold starts of Settings, SurfaceFlinger and its main RenderEngine thread on 4-7, zram
  `lz4`, UMMS off. The app launch affinity property is in the image; its effect was not measured.
- The system installed its rebuilt loader (ShitBootloader 0.3.3, same ramdisk, kernel #26) in `boot` with a kernel trial.
  Second boot: started through it, `kernel trial of slot _a started`, boot confirmed, `boot` equal to `loader.img`. The
  loader closes the trial at the next boot.
- Known: `com.android.se` still crashes twice at framework start. Some apps (GMS, Bluetooth, radio, NFC, Updater) are
  denied `/dev/xr_fbt` by SELinux when they open it themselves.

## 20/12/2026 — 0.3.3 (one ROM) installed from the recovery over 0.3.2

- `HyOS990_S20Plus_20261219.zip` (SHA-256 `ebd8a166…ef63f`) installed by the owner in OrangeFox without Format Data: the first
  recovery ZIP that installs since 01/12/2026, and the first one with the DTBO chosen by model.
- Read back after the boot: `dtbo` equal to `dtbo_y2slte.img`, `boot` and `vbmeta` equal to the ZIP, slot `_a`, `Update
  state: none`, `/data` encrypted and kept, SELinux enforcing, kernel #35, loader failure counter 0.
  `ro.hyos.device=y2slte` and `ro.hyos.model=SM-G985F` set by init; the OTA manifest URL keeps `{device}`.
- zram `lz4`, `/dev/xr_fbt` and the SurfaceFlinger cores as in 0.3.2. Known: `com.android.se` crashes twice at start.
- Pending: an Updater query on 0.3.3, a clean install (Format Data) with this ZIP, and the publication.

## 22/12/2026 — Gboard keyboard bar on the S20+ (checked off the device)

- The two base modules `system_ext/Gboard keyboard bar` and `product/Gboard keyboard bar` (21/12, written and tested on the
  M21s, mist donor) are in the y2slte plan (items 32 and 46 of 85; no `PLATFORMS=`/`DEVICES=`/`REQUIRES=`).
- Both `compile.sh` run against the nezha files of the y2slte port (`out/port/y2slte-lineage`, temporary build and output
  directories, the port untouched): every smali pattern matched once, `miui-framework.jar` kept its class count and
  `MIUIFrequentPhrase.apk` gained the two `HyosGboardBar` classes. No other module touches these two files.
- The height fix reads the Gboard `InputView` padding at run time, so the S20+ navigation bar inset needs nothing else.
- Not in 0.3.3 (built 20/12); the next S20+ build carries it. Not tested on the device; after installing, check the bar and
  that odrefresh compiles a new framework boot image (`miui-framework.jar` is on the boot classpath, docs/miui-keyboard-bar.md).

## 22/12/2026 — MiSound effect tested with the kit (0.3.3)

- `scripts/misound_test_kit.sh install` (main worktree, through the Windows adb with a path-converting wrapper; the
  phone is on Windows): the effect loads on session 0 and the app enables it; the equalizer is audible on the speaker.
- Without headphones the app shows only the equalizer (its design). With Bluetooth headphones the other controls were
  hidden: missing vendor properties, unreadable as `vendor_default_prop` (fixed in the module, see the root AGENTS).
- Live with the properties set by resetprop and SELinux permissive for the test (owner agreed; `setenforce 1` after):
  SoundID and the virtual surround work on Bluetooth headphones; the surround switch turns on and off once the effect
  writes `persist.vendor.audio.3dsurround.enable`. Owner: the surround is one of the best features so far.
- The kit is still mounted until a reboot; the resetprop values also go away with the reboot.

## 22/12/2026 — D2TW over the AOD still failing on 0.4.0

- Owner report. `HyosTouchAodOverlay` enabled, but the bool resolves false: nezha's `FrameworksResCommon_Sys` (priority 100,
  false) wins over ours (priority 10). Module fixed with priority 999 (root AGENTS). Confirmed: the fixed APK bound over the image copy by the temporary KernelSU module `/data/adb/modules/hyos_touchaod_test` (post-fs-data bind mount) made the bool true after a reboot and double tap woke the phone over the AOD (owner). Remove that module after installing an image with the fix (0.4.1).

## 23/12/2026 — 0.4.1 built: HyperOS OS4.0.7.0 and the AIDL chain over gralloc 4 (branch bases-0.4.0)

- `./build.sh y2slte --from base --to images` (log `out/logs/build/20261223T101023Z.rj8xtr.log`, 37 min, code 0): 86 modules,
  HyperOS nezha OS4.0.7.0.XPACNXM as the donor, `vendor/AIDL graphics` installed "over the LineageOS gralloc 4" (mapper and
  allocator identical to the graphics result, no gralloc1 backend library), both binary patches applied (libgui,
  libmisurfaceflinger). The whole split policy compiled with secilc as init does (`-m -M true -G -N`, vendor 202604): OK.
- OTA (`ota_payload.sh y2slte --base out/ota/base/0.4.0`, then `ota_publish.sh prepare`): full A/B package 6.1 GB
  (`HyOS990_y2slte_0.4.1_ota.zip`, timestamp 1798022243) and incremental from 0.4.0 of 604 MB
  (`HyOS990_y2slte_0.4.1_from_0.4.0_ota.zip`, md5 `1182b76f192847f39888a9afab7b1241`; system_dlkm went as a full
  partition, the 0.4.0 base had none); parts and manifest in `out/ota/y2slte/0.4.1/`. Nothing published. The incremental
  is much larger than 0.3.x's because the donor (4.0.5.0 to 4.0.7.0) changed under every HyperOS partition.
- Not tested on the device. Tonight, after installing 0.4.1 through the Updater (local manifest, as 0.4.0):
  1. Boot and screen: the phone reaches the lock screen; `adb shell service check android.hardware.graphics.allocator.IAllocator/default`
     (found); `adb shell 'logcat -d -s HyosMapper4 HyosAllocator4 HyosGralloc4 | tail -30'` (no load error; any "stride ...
     from the plane layout, Arm's ..." line names a format whose stride differs from Arm's, harmless by design).
  2. `adb push out/graphics/y2slte-lineage/current/test/hyos_gralloc4_check /data/local/tmp/` then
     `adb shell su -c 'LD_LIBRARY_PATH=/vendor/lib64 /data/local/tmp/hyos_gralloc4_check'`: PASS expected (NV12M may say
     "info: allocation refused").
  3. Camera: `adb shell dumpsys media.camera | grep -c 'Device '` (cameras listed), then preview, photo (rear and front) and
     video in the app with `adb shell logcat -s HyosMicamAdapter HyosMscl HyosSwFlip HyosMiCopy HyosHwproc HyosJpeg`.
  4. Then the camera hardware tools: `hyos_mscl_test 20`, `hyos_smfc_test`, `hyos_mfnr 4032 3024 6 3` (from
     `out/micam-adapter/y2slte/current/test/`).
  5. D2TW over the AOD with the image's own overlay: remove `/data/adb/modules/hyos_touchaod_test` and reboot first.
- If the screen does not come up (a mapper problem would hit every app): the previous slot still holds 0.4.0.

## 23/12/2026 — 0.4.1 installed: first device results

- Installed by the owner through the Updater (604 MB incremental from 0.4.0, served locally; the Updater first fell back to the
  full package, see root AGENTS), applied in ~3.5 min, postinstall wrote the slot `_a` kernel; booted 0.4.1 on `_a`.
- Graphics: `IAllocator/default` registered, no `HyosMapper4`/`HyosAllocator4` error, screen and apps normal.
  `hyos_gralloc4_check` PASS (8 cases: STRIDE equal to the allocation's, plane layouts identical to Arm's, CPU write read
  back). Run it with `LD_PRELOAD=/system/lib64/libbinder.so LD_LIBRARY_PATH=/vendor/lib64`: with the library path alone the
  system `libbinder_ndk` picks the vendor `libbinder`, which talks to vndservicemanager ("not declared in the VINTF manifest").
- Camera tools: `hyos_smfc_test` PASS (1.7x faster than libjpeg, luma PSNR +0.26 dB); `hyos_mfnr 4032 3024 6 3` gives the
  same bytes as the CPU but takes 1.74 s against 0.49 s (GPU 3.5x slower); `hyos_mscl_test 20` FAIL on exactness: at 1:1 the
  MSCL rounds the chroma (~12% of the pairs differ, mean error 0.06) in the NV21 to NV12 swap, the mirrors and the copy (luma
  identical), and takes 7-14 ms where the CPU takes 4-8 ms.
- Camera app: cameraserver lists 6 cameras. The preview was dead (AOSP `gralloc.default.so` used for the import, then libui
  not reachable) and no photo was saved (engine allocations on DMA-BUF heaps the kernel does not have); fixed in the adapter
  and the service (`docs/micam-adapter.md`, "The gralloc4 vendor") and tested with bind mounts: live preview at ~30 fps and a
  4032x3024 photo saved (SMFC JPEG). The photo took ~5 s, 4.5 s of it in the GPU MFNR, plus a leftover hwproc dump trigger
  (removed; the 1.6 GB of old dumps were deleted at the owner's request).
- D2TW over the AOD: the temporary KernelSU module is gone and `config_powerDecoupleInteractiveModeFromDisplay` resolves true
  from the image's overlay; the owner's double tap test is pending.
- Camera research the same day (bind mounts and `hyos_micam_probe` from a private mount namespace): the Samsung ISP mirror
  works only on the HAL's video stream (multi-plane NV21, 0x11d); the reprocessed still is not mirrored. The rear preview now
  comes from the ISP's own 1440x1080 output (the anchor stream) instead of scaling the 12 MP frame: 300/300 frames with the
  CPU copy; tests paused at the owner's request while the phone was hot (CPU zones 79-84 °C, battery 52.7 °C); once it
  cooled, the MSCL copy: 600/600 frames, 3.5-3.9 ms on the MSCL, right colors. Then the MSCL client got the driver's
  frame rate QoS and context reuse: 12 MP jobs about twice as fast in `hyos_mscl_test`, preview passes unchanged (~3.5 ms). Details in `docs/micam-adapter.md` ("MPP and the Exynos image blocks", "Preview from the ISP").
  The bind mounts (adapter, `hyos_micam_service` from a tmpfs at `/mnt/hyos_kit`) go away at the next reboot.
- Quick thumbnail (the owner's report: wrong colors right after the shutter, right in the gallery): red and blue were swapped
  (dark red scene shown blue, mean RGB 19/22/31 against 22/14/15 in the preview). The core memcpys the NV21 quickview frame
  into the app's YCbCr_420_888 stream, which the app reads as U-V; the service now makes that copy by layout in the app's
  order on the MSCL. Tested with bind mounts: thumbnail 28/15/19 against the preview's 39/19/22, photo saved, no crash,
  3.5-3.8 ms per quickview copy on the MSCL. The phone went from 37 to 77 °C (BIG) during the short test and was cooling
  (65 °C) a minute after the camera closed.
- Photo processing on 0.4.1 (owner: processing first): in a dark scene the night never came on camera 20 (AE fixed at
  30 fps), and once it did (threshold 900) the RAW super night burst aborted the Samsung HAL ("reprocessing fail!!!
  pipeId 209"); a 2x photo (RAW super resolution) aborted it too, so zoomed photos crashed the camera on 0.4.1. The
  HAL cannot capture RAW in its dual seamless zoom mode. Now (bind mounts): YUV night (six 125 ms frames at ISO 3200
  merged by our MFNR, EXIF 1/8 s, 4x brighter than the 30 ms photo), 2x photo saved, no abort; RAW super resolution and
  RAW HDR off on camera 20 (`docs/micam-raw-plugins.md`). The phone stayed at 42-46 °C over these tests.
- YUV HDR on camera 20 (same day, bind mounts): nezha's app has HDR off/auto only ("HDR A" reaches the adapter as
  mode 2). With HDR A and 2 % or more of the preview blown, the burst goes 1.6 EV under and our merge gives the light
  back with a local tone map. Forced in the dark (`/data/vendor/camera/hyos_hdr_force`, night off in a test conf):
  frames at 11 ms, tone gain 3.03 in 81 ms, photo saved, no abort. The phone reached 73 °C once when the camera was left
  open after a menu test; tests waited for it to cool to ~42 °C. A real bright HDR scene is still to be tried.
- The owner's photos of the same afternoon (night in a dim room: 0.12 s ISO 3200, bright and natural; outdoor 1x and 2x
  saved, no abort) left the phone slow and warm: the camera service held 843 MB of photo buffers with no camera open
  (a leak of one 18.3 MB buffer per still request, plus buffers held at the close). Fixed and checked with bind mounts
  (0 left after two photos); the mirror copy of every preview frame moved from the CPU (10-13 ms) to the MSCL. The
  logcat of those photos was lost (the MIVI core fills the buffer in seconds): record with a continuous logcat.
- ISP multi-frame still (owner: try the MF still in the ISP), probe runs with a patched copy of the Samsung HAL in a
  private /vendor overlay, nothing written to the device:
  - camera 20: the MF still started (`isTnrCapture(1) ShotMode[0, 205, 6]`, 5 internal frames), but no reprocessing ran
    (`CAM4 PIPE_3AC ret -38` on every frame) and the stills came back unmerged;
  - ultra wide alone: the TNR merge started (TNR buffers allocated), then ran out of marked frames (ERROR_RESULT);
  - a second patch (mark every preview frame) crashed the HAL.

  Not usable without the Samsung app's request pattern and the dual-mode reprocessing; the CPU MFNR stays
  (`docs/micam-adapter.md`). The stock HAL bind mount was removed after the tests (back to `a1eca6e0`). The phone stayed
  at 53-61 °C during the runs and was at 37 °C, dozing, at the end.
- Camera 20 RAW investigation (same night, probe in a private /vendor overlay): RAW16 on camera 20 reproduces the
  entity-203 failure with the stock HAL. A test copy of the HAL forcing pure bayer reprocessing made the phone reboot with
  a kernel panic (`reset_reason` KPON, bootloader summary `PANIC = DDK/RTA ASSERT`, the camera ISP firmware). The
  kernel log collector only copies the early boot, so the panic's kmsg was not kept. The phone came back on its own; the
  camera kit's bind mounts were redone (newest adapter, service, hwproc and conf), and a quick app check showed the
  preview running. It reached 84 °C right after (boot work plus the camera) and was at 48 °C a few minutes later. Root
  cause and the Exynos ME/ORB/GDC blocks in `docs/micam-raw-plugins.md` and `docs/micam-adapter.md`.
- GDC on the device (`hyos_gdc_test`, root, nothing installed): `/dev/video155` (`video_device`, the same label as the
  MSCL) warps 4032×3024 NV12 exactly with the zero grid and sub-pixel with a grid. It takes 15.7 ms with the camera app open
  and 73-76 ms closed. Two short camera-open checks took the phone to 82-84 °C; it cooled between runs.
- MFNR with the GDC warp (24/12, just after midnight, bind mounts, `/data/vendor/camera/hyos_mfnr_gdc` present): three
  photos of a static scene went through the GDC path. The warp step took 265, 214 and 204 ms, the whole merge 628-702 ms,
  no DMA-BUF was left after closing, and the phone was at 67-70 °C right after each photo. The switch file stays on the
  device so the owner's next photos use it. It goes with the kit's bind mounts at a reboot; delete it to compare.
- 0.4.2 (24/12, owner: the photos look sharper and much quicker, make the OTA, but check the camera first so the 0.4.0
  failure does not repeat): `./build.sh y2slte --from base --to images` exit 0. Checks of the images against 0.4.1 and the
  kit (`verify_042.sh`, mounted read-only on the PC): vendor changed only in `hyos_micam_service`,
  `libmicamera_adapter.so`, `hyos_micam.conf` and the camera MANIFEST, odm only in the hwproc plugin, system_ext not at
  all; every camera file equals the build output (adapter `684e095d…`, the one bound by the kit); the service exports
  `hyos_ion_alloc`, `hyos_micam_resize`, the DMA-BUF heap and `SetTaskProfiles` symbols and the copy interposer; the
  adapter exports `hyos_micam_yuv_copy`; the conf has the YUV night and HDR; the AIDL allocator V2, the HIDL 4.0
  allocator and the compat mapper are present, with no graphics file changed since 0.4.1; vendor and odm SELinux
  identical to 0.4.1. In product only `Updater.apk` changed in content (the other 7 APKs differ only by signature).
  OTA (01:00-02:17, not published): full `HyOS990_S20Plus_0.4.2.zip` 6,139,982,696 bytes (MD5 c0bebb89…, 3 parts),
  incremental from 0.3.3 634,610,057 bytes (MD5 3ee0e982…, the published release the testers have), incremental from
  0.4.1 8,086,786 bytes (MD5 e4926a68…, this phone), manifests for y2slte and y2s in `out/ota/y2slte/0.4.2/`. Base
  `out/ota/base/0.4.1` saved by hand first (timestamp 1798022243, lz4hc 9). 12 GB left on the out/ disk. Pending:
  install through the Updater from a local manifest, test the camera without the kit (preview, rear and front photo,
  video), then publish.
- 0.4.2 installed (24/12, ~04:10) through the Updater from a local manifest (busybox httpd on 127.0.0.1:8099, 8 MB
  incremental from 0.4.1). The 0.4.1 Updater still lacked the `current_rom_file_name` fix and fell back to the full
  package (404); the key was removed by hand again (backup `UPDATER_PREF.xml.042.bak`). Booted slot `_b`, merged.
  Base 0.4.0 and the 0.4.1 OTA parts deleted with the owner's OK (26 GB free).
- Camera from the image, no kit (files equal to the build): rear photo (MFNR 2.6 s right after boot under memory pressure,
  lmkd killing background apps; later 0.48-0.51 s), three front photos saved (two then moved to the gallery trash),
  no crash. Video: blurred video mode, no recording: `MediaRecorder` prepare failed because 4K60 HEVC got the software
  `c2.android.hevc.encoder`. Cause: `debug.stagefright.ccodec=1` from the HyperOS system build.prop leaves every
  `c2.exynos.*` codec out of the list (`docs/lineage-base.md`), so video never recorded on 0.4.0-0.4.2. With
  `resetprop debug.stagefright.ccodec 4` and mediaserver restarted: 4K60 HEVC recorded at 59.5 fps (668 frames in
  11.2 s, 46 Mbit/s, AAC) on `c2.exynos.hevc.encoder`, the adapter's `recordingMaxFps 60` in the session. New module
  `vendor/Exynos Codec2 on LineageOS`; 0.4.2 must not be published without it.
- Gboard keyboard bar on 0.4.2 (owner, same night): black band under the keyboard until the first key press, and an
  always empty clipboard (`InputProvider` refused Gboard: "Permission Denied: 非法应用禁止访问数据"). Both fixed in
  `port/product/Gboard keyboard bar` (pre-draw padding clear; Gboard in the provider's package and certificate lists).
  Bind mount of the rebuilt, signed `MIUIFrequentPhrase.apk` (`/data/local/tmp/kbfix2`): clipboard entries read (8),
  insert accepted, copy and paste confirmed by the owner. Goes with the next build.
- 0.4.3 built and its OTA prepared (24/12, 06:20-08:16, not published): base 0.4.2 saved first (`out/ota/base/0.4.2`,
  timestamp 1798083347, the owner's phone), `./build.sh y2slte --from base --to images`, then the OTA. Content over 0.4.2:
  `vendor/Exynos Codec2 on LineageOS` (`debug.stagefright.ccodec=4` checked in the vendor build.prop), the Gboard keyboard
  bar fixes (pre-draw padding, clipboard allowlists; both found in the rebuilt `MIUIFrequentPhrase.apk`) and
  `product/Gboard` (`LatinImeGoogle.apk` `3204578d…` present; Sogou, MiType, Baidu and iFlytek gone; the security keyboard
  kept). Packages: full `HyOS990_S20Plus_0.4.3.zip` 5,941,723,912 bytes (3 parts, smaller than 0.4.2 without the Chinese
  keyboards), incremental from 0.4.2 114,890,114 bytes, from 0.3.3 674,268,940 bytes; manifests for y2slte and y2s with
  both incrementals, timestamp 1798105280. 13 GB left. Pending: install on the owner's phone (local manifest), test
  video, Gboard and the keyboard bar, then publish (with the XDA thread, `docs/xda/s20plus-thread.bbcode`).
- 24/12/2026 — The 0.4.3 images above predate `hyos_ime_cleanup` (`port/product/Gboard`): an OTA from 0.4.2 or 0.3.3 keeps
  Baidu and iFlytek in `/data/app` (seen on the M21s). Only product changes. The owner chose to leave it for the next update (0.4.4):
  0.4.3 stays as built.
- 24/12/2026 — **0.4.3 published** (owner's go-ahead while away, the S20+ was with the owner): release `0.4.3` of
  At30c/HyOS990-OTA, latest (full, incrementals from 0.3.3 and 0.4.2; MD5 checked before the upload; live manifests
  answer 0.4.3). Not installed on this phone before publishing. Next on the phone: install through the Updater (the
  incremental from 0.4.2), test video, Gboard, the keyboard bar, and check whether Baidu or iFlytek took the keyboard.
- 24/12/2026 — **0.4.3 installed on this phone** by the owner through the Updater (published manifest, incremental from
  0.4.2), first boot 18:28. Checked over adb: `ro.hyos.version` 0.4.3, slot `_a` ("booting from target slot"), merge
  finished within ~5 min, no RescueParty (only the usual `RescuePartyPlus` BootMonitor line). The ShitBootloader
  kexec'd `_a` (`boot_pending` holds the current boot id; the slot images of `_a` and `_b` are the same kernel,
  `dd187875…`). `debug.stagefright.ccodec=4` and the `c2.exynos` codecs listed (video). Gboard is the default keyboard;
  Sogou and the system MiType are gone. First boot ran hot (CPU 69-77 °C, load 35 during dexopt and the merge, back to
  52 °C once merged); battery at 17 % on USB.
  - Baidu, iFlytek and Xiaomi Type (`com.xiaomi.type`) are still installed and enabled as keyboards: the Xiaomi store
    (`com.xiaomi.market`) had updated them on 10/12, so they live in `/data/app/~~...`, not at the preinstall paths the
    first `hyos_ime_cleanup` checked. The script now also removes Xiaomi store copies and `com.xiaomi.type`, once per
    device (root `AGENTS.md`); dry run here as shell found the three, nothing removed.
  - `com.android.se` (SecureElement) crashed twice after boot (`BackgroundServiceStartNotAllowedException` in
    `SEApplication.onCreate`, when the phone or `com.miui.tsmclient` binds to it): not new, the same crash is in logs
    since 02/12 (`out/logs/fphal-test-20261202`, `nfc-test-20261204`, `wifi-other-20261204`). Open, low priority.
  - `sbl.log` writes "kernel started by kexec" twice per boot (same timestamp) since 0.3.6: one boot, not a reboot.
  - Pending: the owner's tests of video, Gboard and the keyboard bar.
- 24/12/2026 — **Recovery ZIP 0.4.3** (owner's request): `./build.sh y2slte package --format zip` from the 0.4.3 images
  (no rebuild; 11 min): `HyOS990_S20Plus_20261224.zip`, 6,301,070,448 bytes, SHA-256 `1951729c…9365316`,
  `hyos_build_info.txt` version 0.4.3, timestamp 1798105280 (the published OTA), both models. Copied to the owner's Drive
  folder (Google Drive for desktop, `G:\Meu Drive\HyOS`; copy hash checked, line added to the folder's `SHA256SUMS`);
  the 0.3.3 ZIP was removed from the folder at the owner's request (still in `out/package`). `docs/install.md`,
  `docs/beta-status.md`, `docs/changelog.md` and the XDA draft now name the 0.4.3 ZIP for fresh installs. Not installed
  from the recovery on a phone (same images as the OTA this phone runs).
- 24/12/2026 — **New OrangeFox tested on this phone** (owner's request): OrangeFox_y2s `0073e18`, run 51673341619, with the
  fastbootd A/B change of 22/12 and the 0.4.3 kernel (build #36, Image `7d965196…`) in both variants.
  - Backup of the old recovery (`14e1ebd3…`, the 01/12 build with the 26/11 kernel) in
    `out/backup/y2slte-recovery-20261224/`; artifact and Odin packages in `out/orangefox/run-51673341619/` (the Odin tar
    is the old one with only `recovery.img` replaced: same ustar format, `vbmeta.img` `4a86be78…`, `cache.img` `99e14996…`).
  - Written with root `dd` from the running system, read back (`374ff3fd…`), `adb reboot recovery`: kernel #36,
    `hyos_slot status` reads the table (`_a` confirmed, `_b` not bootable after the merge), `ro.boot.slot_suffix` deleted
    ~24 s after start-up (`hyos_slot_suffix.sh clear`), one adb to mtp,adb switch at 32 s and then a stable connection.
  - fastbootd (`adb reboot fastboot`): `is-userspace yes`, `current-slot a`, `slot-count 2`, `slot-successful:a yes`,
    `slot-unbootable:b yes` (empty before the change); `fastboot reboot recovery` back.
  - The owner's PIN on the OrangeFox screen: "Data successfully decrypted", `/data/media/0` and `system_ce` readable.
  - Rebooted to the system: boot completed in 46 s, unlocked with the PIN (`sys.user.0.ce_available=true`); only the old
    `com.android.se` crash in the crash buffer.
  - The four OrangeFox files of the Drive folder (img and Odin tar of both models) were replaced in place; the Drive
    item ids stayed the same, so the XDA links still work. The y2s (5G) build is still untested on a phone.
- 24/12/2026 — **Face unlock test vendor on this phone** (owner's go-ahead): `vendor_a` = `vendor_face.img` (`567fad73…`,
  the 0.4.3 vendor plus the Samsung face HAL files and a VINTF fragment; `docs/face-unlock.md`). Booted and unlocked with
  the PIN normally. The SEC_FR TA opens and answers in TEEGRIS; the camera search fails (no Samsung face camera behind the
  MIVI adapter). **Before any OTA, flash the 0.4.3 vendor back** (`out/face-vendor/y2slte/flash_vendor.sh
  out/ota/base/0.4.3/vendor.img`, `c0c757d8…`): the incremental checks the source partitions. Earlier the same evening a live
  `hwservicemanager` restart left the PIN unlock broken until a reboot; never restart the HALs on a running phone.
- 24/12/2026 — **Camera app resets the phone with the face test vendor 3** (owner's report, reproduced three times while
  logs streamed to the PC; evidence in `out/logs/y2slte-camera-mcsc-fault-20261224/`). Every reset is a kernel panic
  `Unrecoverable System MMU Fault!!` from the ISP: `From [MCSC], SysMMU WRITE PAGE FAULT at <DVA>` (0x45254000, 0x32894000,
  0x274ca000), `Pablo IS FAULT HANDLER`, while the MCSC wrote a full-size output on port M1P (frames 297, 85 and 8; in/out crop
  4032x3024 or 4032x2268) a few seconds after the MIVI rear camera opened. Found in the crashed kernel's `last_kmsg` that the
  ShitBootloader keeps in `/cache/shitbootloader/logs/N/` (the pstore console is the loader's own boot; `dmesg-ramoops-0`
  only holds the end of the panic). The third reset happened with `libhyos_secure_camera.so` hidden by a bind mount
  (`hyos_micam_service` logged "no secure camera provider"), so the secure provider is not the cause; the micam sources have
  no change since the 0.4.3 build besides the provider hook. The VPL/Nfd and `CAM(4)` reprocessing lines of the last
  session also appear in the working 0.4.2 sessions. Open: whether the plain 0.4.3 vendor (Exynos Codec2 on, the only
  camera-adjacent change since 0.4.2) does the same; the test vendor is still on the phone.
- 24/12/2026 (night) — **Camera reset found: a 0.4.2-0.4.3 camera regression, fixed in the adapter** (owner's tests; logs
  in `out/logs/y2slte-camera-mcsc-fault-20261224/`). Test vendor 4 (`797ec3f4…`: the 0.4.3 vendor plus only the secure
  provider pieces; diffed against the 0.4.3 image, only the service, the library, the VINTF fragment, the rc line and
  `vendor_service_contexts` differ) was flashed with the owner's permission for that exact command. It reset with the
  provider registered without vendor tags (`/data/vendor/camera/hyos_seccam_notags`), then again with the provider switched
  off (`hyos_seccam_off`, only `internal/0` registered) on the fourth opening, so the secure provider was never the cause.
  Every crashed boot has one MCSC M1P write (the 12 MP frame through the preview callback port) and it is the fatal one;
  before it the adapter logged "no free anchor buffer" and the HAL got requests with `PREVIEW(0) ... CB(1)` (the plain
  0.4.3 session and the kit run were lucky: the camera files are identical). Fix in `src/session.cpp` (root `AGENTS.md`):
  no request of the fusion camera goes to the HAL without its anchor buffer. Bind-mounted test (adapter `9e98c51a…`): 19
  openings, no reset, two exhaustions caught (waited 13 and 10 ms). The phone stays on test vendor 4 with `hyos_seccam_off`;
  the bind mount ends at the next reboot, which brings back the old adapter (same bug as 0.4.3) until 0.4.4. The USB link
  dropped several times while the owner handled the phone (uptime checked each time: not resets).
- 25/12/2026 — **Face unlock as a port module (test build, not built yet)**: `devices/y2s/port/vendor/Samsung face unlock`
  (`REQUIRES=FACE_UNLOCK=samsung`, new key in `devices/y2s/device.conf`, inherited here; `BLOBS=y2s`, the Samsung recipe of
  G986BXXSNHYB1): the stock face HAL and its libraries, the six HIDL interface libraries from the stock system image, the
  secure camera provider library (`scripts/seccam_build.sh`), its VINTF fragment, interface line and service context,
  `hal_face_default` for the HAL with TEEGRIS, `/dev/s5p-smem` and cameraserver rules, **permissive** for the first test
  (to collect the AVCs of an enrollment and an unlock), and the face feature; `product/Stock display calibration` adds
  `config_biometric_sensors` `1:8:255` with the key. The phone still runs test vendor 4. `docs/face-unlock.md`.
- 25/12/2026 — **Memory on 8 GB** (owner's report: stutter leaving apps, mostly with Hyper Island; "the same problem as the
  M21s"): benchmark `s20bench_dev.sh` (scratchpad) 14 apps x 2 with the values set live (`setprop`, `lmkd.reinit`):
  cold launches 22/27 -> 19/28 (PSI 700 ms and the cw check) -> 8/27 (file cache threshold 600 MB), lmkd kills 31 -> 26
  -> 0, average 1463 -> 1131 -> 1056 ms. The phone keeps these persist properties (they survive reboots until the
  module's image). Modules `platforms/exynos990/port/system/Memory tuning for 8 GB` and `devices/y2s/port/vendor/Dalvik
  heap of the stock S20+`, not built. `docs/hyperos-perf/memory.md`.
- 25/12/2026 — **Reclaim for zram** (owner: the stutters felt a little more often after the lmkd values): the vendor
  `init.exynos990.rc` wrote swappiness 60 at boot completed (HyperOS writes 100). Benchmark `s20bench2.sh` (scratchpad),
  values set live: janky frames 24.4 % -> 12.9 %, direct reclaim stalls 57 -> 14 k, average launch 1335 -> 625 ms with
  swappiness 160 and `watermark_scale_factor` 100; both are live on the phone until its next reboot (the lmkd persist
  properties stay). Module `platforms/exynos990/port/vendor/Memory reclaim for zram`, not built.
- 25/12/2026 — **Hyper Island traces**: lmkd file-cache threshold 600 MB -> 1 GB (the phone had drowned in zram: 82 s of
  direct reclaim per 22 s, half of the SystemUI frames janky; 19 % after); live on the phone. Each return home allocates
  about 20 full-screen 18.3 MB buffers (launcher and its quicksearchbox and personalassistant overlay windows). The phone
  keeps `debug.hwui.renderer=skiagl` (SystemUI restarted on OpenGL for a test) until its next reboot.
  Long SystemUI frames = the Mali driver reclaiming memory inside `vkQueueSubmit`; `watermark_scale_factor` 200 (live
  now, in `Memory reclaim for zram`) cut the frames over 50 ms from 43 to 13 under pressure.
- 25/12/2026 — **Face unlock works** (owner's tests, test vendor images flashed with the owner's go-ahead): enrollment
  (test vendor 5 with the fixes live, permissive) and unlock (vendor 5, then test vendor 7 with the final module,
  enforcing: `Authenticated! Modality: face`, 0.94 s). The phone runs test vendor 7 (`vendor_face7.img`, `4f4847ea…`)
  and, until its next reboot, the test `services.jar` (`59171e09…`, bind mount from `/data/local/tmp/services3.jar`;
  after a reboot without it the face entry breaks fingerprint and the unlock result is lost). The face template files
  in `/data/vendor_de/0/facedata` were handed from root (manual test HAL) to system. Enrollment screen without preview.
  `docs/face-unlock.md`.
- 25/12/2026 — Face removal and a new enrollment under enforcing work (test vendor 7) after a `services.jar` fix for
  the stuck face queue (skipped challenge revoke); the phone now runs the test `services.jar` `7fb9219d…`
  (`/data/local/tmp/services4.jar`, bind mount until the next reboot).
- 25/12/2026 — Enrollment preview and the HyperOS enrollment success screen work (owner's tests, test vendor 7,
  live `services.jar` `ca575393…` from `/data/local/tmp/services9.jar` and the allocator rule added with `ksud sepolicy`,
  both until the next reboot): preview inside the ring circle, the ring runs its five segments and the success screen
  appears. The phone has a face enrolled.
- 25/12/2026 — up_param read from this phone (read-only, `dd`): a GNU tar of 25 JPEGs modified by another ROM
  (logo.jpg 1440x3120, no `svb_orange.jpg`/`booting_warning.jpg`, data of an older archive after its end), SHA-256
  `1d2c9ab9…`. Copy in the session scratchpad and `/data/local/tmp/up_param.bin`. Not written: the splash module
  (`docs/splash-logo.md`) waits for a device test.
- 25/12/2026 — Splash written to this phone's up_param by hand (owner's go-ahead): `hyos_up_param apply` as root, original
  in prism `/mnt/rescue/hyos990-boot/up_param_orig.bin`, partition now `8dd4e943…`; after a reboot S-Boot draws the
  MI splash. The owner asked for a bigger bottom block on the bottom edge (done in splash.svg, not written yet).
  The reboot dropped the live face fixes; reapplied (ksud rules, services9.jar, `postboot_face.sh` in the scratchpad).
- 25/12/2026 — IVibratorExt HAL tested live: `vendor.vibrator-default` stopped, the new HAL run from `/data/local/tmp`
  (`vib_hal_ext`), `vib_probe` samples played through `getExtension()`, the original HAL started again (running).
  Played again with the owner holding the phone: all five samples "perfect" (owner, 25/12/2026).
- 25/12/2026 — Mali driver survey (read-only; `docs/mali-driver-update.md`): this phone runs `r38p1-01bet0` with
  Vulkan 1.1.213 (SurfaceFlinger and HWUI already on Vulkan). The Motorola Edge 40 (same G77) has `r49p1` on kernel 6.6
  with MediaTek libraries; the Galaxy M35 (Exynos 1380, G68) keeps an Android 13 vendor with `r38p1-01eac0` but declares
  Vulkan 1.3, and both list the G77. Next: the M35 driver in a private mount namespace for one probe (not run).
- 25/12/2026 — 0.4.4 built on GitHub Actions (run 51865494853, commit `aca6e3c`, 1 h 51 min; face unlock, splash, IVibratorExt):
  recovery ZIP `HyOS990_S20Plus_20261226.zip` (`ab1bcb33…`), full OTA `HyOS990_y2slte_0.4.4_ota.zip` (`98ad7312…`) and the
  first incremental made on Actions, `HyOS990_y2slte_0.4.4_from_0.4.3_ota.zip` (124420913 bytes, `dcbd3c2b…`; base rebuilt
  from the published 0.4.3 by `ota_base.sh`). Artifact `HyOS990-y2slte-0.4.4-aca6e3c` until 02/01/2027. Not installed or
  published yet.
- 25/12/2026 — Mali probe run on this phone (owner's go-ahead; `modules/exynos990/mali/tests/vkprobe.c` in
  `/data/local/tmp/vkm35`): installed driver Vulkan 1.1.213, 87 extensions, GPU jobs correct. The Galaxy M35 driver,
  bind-mounted in a private mount namespace for the probe only, refuses the GPU (built for model 0x9002 r1p1, this
  G77 is 0x9080 r0p1). Installed files unchanged afterwards, no mount left; the M35 libraries were deleted.
- 26/12/2026 — 0.4.4 installed on this phone (owner's request) from the Actions artifact: full OTA pushed to
  `/data/ota_package` (SHA-256 checked) and applied with `update_engine_client` (12.5 min, `kSuccess`, slot `_b`). The
  payload had no postinstall (Git mode bug, see the root AGENTS), so the 0.4.4 `boot_slot.img` (`29316b43…`) was copied
  to prism `boot_b.img` by hand (old one kept as `boot_b_prev_0043.img`). Booted `_b` through the loader (kexec),
  `ro.hyos.version=0.4.4`, snapshot merge running. Checked after the PIN: up_param logo already the 0.4.4 one
  (`e7194021…`, the `hyos_splash` fallback had nothing to write), `IVibrator/vibratorfeature` registered and
  `sys.haptic.dynamiceffect.richtap=true`, the Samsung face HAL running with the services.jar bridge (FaceProvider: 1
  enrollment, 1 accepted unlock this boot); hal_face_default denials on system_prop/vendor_hwc_prop reads and mi_ext
  cust_features getattr (not blocking). Recovery ZIP copied to the Drive folder, the 0.4.3 ZIP removed there.
- 26/12/2026 — Owner's test of 0.4.4 (face, fingerprint, vibration), read from the log: face unlock accepted on the
  keyguard in 1.1 s (`FaceAuthenticationClient` requestId 3), the next face session cancelled by a fingerprint unlock
  (accepted), no HAL deaths; vibration through `VibratorManagerServiceImpl`, the HAL got two `configStrengthForEffect`
  calls through IVibratorExt (effect 5, 1 and 0.625) and no dynamic effect during the test. Seen, not from this
  release's changes: the keyguard face icon reads the missing `Settings.Secure display_density_forced` (exception
  caught), and `com.android.se` crashes twice at boot (`BackgroundServiceStartNotAllowedException` starting
  `SecureElementService` from `SEApplication.onCreate`). Rebuild with the postinstall fix: Actions run 51890784948.
- 26/12/2026 — 0.4.4 rebuilt on Actions with the postinstall fix (run 51890784948, commit `a48519b`): both OTA packages
  (full and the incremental from 0.4.3) now carry `--postinstall system:system/bin/hyos_kernel_slot`. Artifact
  `HyOS990-y2slte-0.4.4-a48519b` until 02/01/2027. Not published (waits for the owner).
- 26/12/2026 — Working environment (not the phone): the Kingston out/ disk was formatted by the owner as NTFS (`D:`);
  `out/` now lives inside the WSL disk, so the tools, downloads and the 6.18 kernel clone that were on it must be fetched
  again when needed (`./build.sh deps`, a clone of At30c/HyAndSSM-Kernel, whose commits were all pushed).
- 26/12/2026 — 6.18 USB serial shell tested on this phone (owner's request; HyAndSSM `exynos990-6.18` `09f4b0b5e`,
  Actions run 51977634613): `out/diagnostics/kernel-6.18-test/usb1/test_boot_usb1.img` (`6f23c553…`) copied to
  `/cache/shitbootloader/test_boot.img` after checking that slot `_b` was confirmed in misc (no try spent). It was also
  the first start of the 0.4.4 loader written to `boot` at 00:22 (kernel trial armed, `boot_prev.img` on prism). The
  6.18 kernel came up as "USB Serial Device (COM12)" on Windows 25 s after `adb reboot`: DWC3 configured at high speed,
  no deferred probe, watchdog fed past 54 s; `reboot -f` from the shell went back to HyOS990 0.4.4 (boot completed,
  `kernel_trial` now `started=1`, cleared on the next confirmed boot). Live logs in `.../usb1/live/` and in HyAndSSM
  `docs/data/usb-618-usb1-20261226.txt`.
- 26/12/2026 — 6.18 SuperSpeed PHY tested with the USB 2 cable (owner's request; HyAndSSM `188e751bc`, Actions run
  52003142655): `test_boot_usb2.img` (`88fdfa55…`) one-shot after checking slot `_b` confirmed. The PIPE3 PHY started
  (orientation GPIO 1, no PLL/CDR timeout) and the gadget connected at high speed. My `devmem` reads of the PHY after
  init (clocks gated) hung the HSI0 bus and panicked the test kernel; the loader saved the console and booted HyOS990
  0.4.4 (boot completed; the kernel trial of the 0.4.4 loader passed and `kernel_trial` was removed). Even the 4.19
  kernel links at high speed with this phone's cable: the SuperSpeed run waits for a USB 3 cable. Logs in
  `out/diagnostics/kernel-6.18-test/usb2/live/`.
- 26/12/2026 — adb over FunctionFS on the 6.18 test kernel (owner's request; HyAndSSM `e021f6e82`, Actions run
  52005521544): the adbd overlay came from this phone's HyOS990 0.4.4 (`hyandssm/tools/adbd_bundle.sh`, adbd and 16
  libraries checked by SHA-256; `out/diagnostics/kernel-6.18-test/adbd/`). Before that, the generated bionic property
  area was read by this phone's `getprop` in a private mount namespace (system properties untouched).
  `test_boot_usb3.img` (`7c8e365a…`) one-shot with slot `_b` confirmed: Windows bound "ADB Interface" by itself,
  `adb shell` as root, push/pull 64 MB at 32/39 MB/s with identical hashes, serial shell alive too; `reboot -f`
  through adb brought back HyOS990 0.4.4 (failures 0). Logs in `out/diagnostics/kernel-6.18-test/usb3/live/`.
- 26/12/2026 — Touch tested on the 6.18 kernel (owner holding the phone; HyAndSSM `497a7691a`, Actions run 52007842305):
  `test_boot_touch1.img` (`ba7e6e7d…`, with the adbd overlay) one-shot with slot `_b` confirmed. The Y79A controller
  probed through upstream `s6sy761` (device id 0x4537, 4096x4096, 17 TX channels) with its S2DOS05 supplies on
  i2c-gpio; 25 s of the owner's touches: full X range, 80 touches, up to 3 fingers, 83 Hz, no errors. `reboot -f`
  brought back HyOS990 0.4.4 (failures 0). Logs and the raw events in `out/diagnostics/kernel-6.18-test/touch1/live/`.
- 26/12/2026 — 6.18 touch report rate (owner holding the phone; touch1 image again): the controller reports at 60 Hz
  (frame intervals 16-17 ms; the earlier "83 Hz" counted one SYN per finger). Samsung's scan rate command 0x94 took HS120
  and game mode and read them back, but the rate stayed at 60 Hz: the touch follows the panel, which runs at 60 Hz on
  the 6.18 kernel. Restored before rebooting; HyOS990 0.4.4 came back (failures 0). Raw captures in
  `out/diagnostics/kernel-6.18-test/touch2/live/`.
- 26/12/2026 — Touch rate on HyOS990 0.4.4 with the display at FHD+ 120 Hz (owner switched the resolution): the 4.19
  `sec_touchscreen` reported at 8-9 ms (61 of 64 intervals, 117 Hz mean, short swipe), against 16-17 ms with the
  6.18 panel at 60 Hz: the touch follows the panel rate. Capture in `out/diagnostics/kernel-6.18-test/touch2/live/`.
- 26/12/2026 — Panel in FHD+ 120 Hz on the 6.18 kernel (owner holding the phone; HyAndSSM `4010b534e`, Actions run
  52013891714): `test_boot_fhd1.img` (`2562c969…`, with the adbd overlay) one-shot with slot `_b` confirmed. The DRM
  driver switched panel, DSIM and DECON to 1080x2400 at 120 Hz at boot; the DECON frame counter ran at 120.9 frames/s.
  The touch stayed at 60 Hz until the panel's TSP_HSYNC packet (`B9 01 C0 81 09 …`, from the Samsung panel init, which
  the bootloader does not send) was written by hand through the DSIM FIFO: then 120 Hz (8-9 ms). HyAndSSM `149213dca`
  sends it from the panel driver: test fhd2 the same day (`06af92cb…`, nothing by hand) gave 1,011 of 1,077 touch
  intervals at 8-9 ms. `reboot -f` brought back HyOS990 0.4.4 (failures 0). The
  owner's view of the FHD+ picture and its brightness (still the 60 Hz tables) is pending. Logs and raw captures in
  `out/diagnostics/kernel-6.18-test/fhd1/live/`; record in HyAndSSM `docs/data/display-618-fhd1-20261226.txt`.
- 27/12/2026 — **60 Hz ignored at FHD+** (owner's report on 0.4.4: always 120 Hz). Cause: the LineageOS HWC3 reports every
  mode in config group 0 and the HyperOS SurfaceFlinger proposed the 1440x3200 60 Hz mode ("Preferred mode 0 is
  disallowed"), so the 60 Hz policy was dropped. New module `vendor/HWC config groups per resolution` (one group per
  resolution in `libexynosdisplay.so`, `docs/refresh-rate-120hz.md`). Tested with a KernelSU test module
  (`/data/adb/modules/hyos_hwcgroup_test`, a bind mount of the patched library; it skips itself once the vendor library
  is the patched one) and a reboot: 60/120 Hz and FHD+/QHD+ switch the panel modes. The test module stays on the phone
  until an image carries the fix; delete it then.
- 27/12/2026 — **Face unlock moved to the HyOS990 AIDL face HAL** (owner: switch the S20+ after the M21s
  test). `FACE_UNLOCK=hyos` in `devices/y2s/device.conf`; `vendor/Samsung face unlock` keeps the S20+ engine, the
  libsecfr_foundation and libsecfr_model changes and the secure camera provider, installs the HAL
  (`scripts/face_hal_build.sh` with the module's libraries) instead of the stock HIDL service, and adds the preview
  rules to its SELinux; `port/system/Samsung face unlock in the framework` and the face sensor entry of
  `product/Stock display calibration` are no longer installed. Checked off the device: the S20+ libFaceService has
  the same API (`docs/face-hal.md`, "S20+"), the HAL links against the S20+ libraries, the SELinux step runs and the
  policy compiles. Not tested on the phone; the face enrolled through the HIDL service is removed at the first boot.
- 28/12/2026 — **Face unlock on the HyOS990 AIDL face HAL tested** (Actions run 52193131423, commit `5938159`,
  `HyOS990_S20Plus_20261228.zip` in the Drive folder, installed by the owner through OrangeFox). Owner test: enrollment
  with the live preview, the ring and unlock work. The HIDL path left the repository the same day (root `AGENTS.md`:
  the `services.jar` module and the face sensor entry of `product/Stock display calibration`).
- 28/12/2026 — **Donor ISA check for the Exynos 990** (owner: look for a donor closer to the S20+ in performance and
  hardware, and avoid the M21s SIGILL). The three core types expose ARMv8.2 + LSE + RCpc (`ldapr`) + dot product +
  FP16 + AES/SHA1/SHA2 + CRC32, and nothing newer (no SVE/SME, i8mm, bf16, RCpc2 `ldapur`, JSCVT, FCMA, SHA3, FHM,
  non-hint PAC, MTE, MOPS). LLVM's `exynos-m5` model has no RCpc (the clang 14 assembler refuses `ldapr` for it), but
  the LineageOS 24.0 vendor the S20+ runs (`ro.bionic.cpu_variant=cortex-a55`) carries 3,837 inline `ldapr` in 175 of
  its 546 64-bit binaries, vendor libbinder (80) and libutils (61), the HWC3 composer, the power HAL and
  wpa_supplicant among them (`out/analysis/s20-vendor-isa/ldapr.tsv`), and the rodin MIVI camera libraries
  (libmicamera_hal_core 132) run at 4K60: the M5 cores execute RCpc. So a MediaTek system built for Cortex-A55, which
  killed the ARMv8.0 Exynos 9611, runs here. Full scan of every 64-bit ELF in system and system_ext for instructions
  beyond that set (clang 14 llvm-objdump with every extension it knows, classifier self-tested): rodin OS4.0.5.0
  (MediaTek, 1,729 files, 102 findings) and nezha OS4.0.7.0 from the 0.4.4 package (the system this phone runs, 1,906
  files, 111 findings) have the same files in the same categories (bionic MOPS/SME/MTE helpers, libyuv and libjxl
  `_I8MM`/`N_SVE2_128` variants, libcrypto, libstagefright), all runtime-dispatched or dead on this phone, and init
  has none; rodin adds only MediaTek NeuroPilot/TFLite libraries (`libtflite_mtk`, `libneuronusdk_adapter`). Results
  in `out/analysis/s20-donor-isa/`. Still to check for a new donor: the native libraries of its product apps. Visual
  level of the candidates (HyperOS 4 builds): nezha V1 6/6 and V2 4/4/4 (ULTRA, the highest), amethyst V1 3/3 and V2
  2/2/2 with background blur unsupported, rodin V1 4/4 and V2 2/2/2.
- 28/12/2026 — Hyper Island stutter (owner's report, worse with the glass material). Phone on 0.4.4 (20261228 ZIP),
  FHD+ 60 Hz (`peak_refresh_rate=60` in the settings), glass props from persistent props in /data
  (`background_blur_supported`, `bionic_material_supported`, `advanced_visual_release` 6, `status_default`), no image
  sets them. Read-only measurements with the owner repeating the gestures (gfxinfo, SurfaceFlinger `--timestats`
  enabled for the test and disabled after, GPU and core samplers): GPU 12% busy; SystemUI main and render threads 84%
  of the time on the A55 cores during the island's continuous animation; glass 12% janky island frames, frosted
  5.9%. With the owner's approval the two threads were pinned live (`taskset`, undone after): cores 4-7 2.1%, the
  Mongoose cores alone 8.1% (they fought SurfaceFlinger). Load average 14 is the TEEGRIS kernel threads in D state;
  memory tight (88 MB free, 3.7 GB swap).
- 28/12/2026 — Kernel patch `0035` (branch `xr-fbt-anim`) as a one-boot test kernel: `test_boot_xrfbt2.img`
  (`f4a70eed…`, Image of Actions run 52428574253 in the 0.4.4 slot image `967d5883…`, running device tree as raw dtb)
  in `/cache/shitbootloader/test_boot.img` after checking slot `_a` confirmed (misc `9f`); booted in about 75 s with
  `sbl.test=1`. Results by live tunables: Mongoose first and `sticky_ms=1000` gave 2.3% janky island frames and 7.3%
  SystemUI frames over 16.7 ms (p99 57 ms, 32 SurfaceFlinger missed frames), the owner felt it improved but still lags
  under heavy load; `sticky_ms=100` 6.8%/18.0%; the A76 cores first 10.7%/26.5% ("seems worse"). The first test image
  (Samsung DT table in the dtb section) was refused by the loader and the phone booted the normal kernel. The next
  reboot returns to the 0.4.4 kernel. Files in `out/diagnostics/xr-fbt-0035/`.
- 29/12/2026 — Media stutter (owner: TikTok, BitChord and everything with a codec, since the start; the island also
  with the frosted material). Phone still on the one-boot `0035` test kernel. Read-only first: the island threads sat
  on the Mongoose cores at their lowest clock (546 MHz in 91 % of samples; `0035` gives sticky threads no frequency
  margin); a live `scaling_min_freq` floor (owner's approval) was undone by the `pixel-libperfmgr` power HAL after 16 s.
  Memory was the main cause: in about 2.5 min of TikTok and BitChord, 4744 direct reclaim stalls (31/s), 1.2 GB swapped
  in and 1.8 GB out, 11.7 % janky frames, no lmkd kill; video on the Exynos hardware decoder. `watermark_scale_factor`
  was 10 because init drops `vendor.watermark_scale_factor` from `/vendor/build.prop` (fixed in the port, see the root
  AGENTS). With the owner's approval: `watermark_scale_factor` 150 live (19 stalls/s, 7.1 %), then the AOSP lmkd limits
  of the amethyst/rodin product props as `persist.device_config.lmkd_native.*` (`thrashing_limit` 30,
  `thrashing_limit_decay` 50, `swap_free_low_percentage` 20, `swap_util_max` 90, `psi_complete_stall_ms` 150): 0.1
  stalls/s and 8.4 % janky, but the recents were cleared at the start of that run and lmkd killed nothing, so it is not
  a clean comparison; the owner felt the difference. The lmkd properties persist across reboots (still set); the
  watermark returns to 10 on reboot until a build with the fix. Also seen: `bcm477x_wq` + `spi14` about a quarter of a
  little core with location off, `HubConnection` about 10 % (Play Services activity recognition), Instagram's main
  thread 10 % in the background.
- 29/12/2026 — GPS (owner: "it does not work well"). BCM4775 with gpsd/lhd and the Samsung GNSS HAL 2.1; the same
  chip hosts the sensor hub, so the `bcm477x_wq`/`spi14`/`HubConnection` load was sensor traffic (Spotify holding the
  accelerometer and linear acceleration), not GNSS. With the owner's approval, live: gps_debug.conf with the Broadcom
  orbit server bind-mounted for system_server, configuration reloaded and orbit data injected (180915 bytes, stored by
  gpsd as lto2.dat); gps.xml with logging bind-mounted for gpsd; gpsd restarted four times (HAL and lhd untouched);
  the two `*.pipe.to_jni.lock` files changed to system:system 0660 (persist in /data). Window tests (aiding data
  cleared before runs 2-5): TTFF 100.7, 142.6, 222.3, 86.1 s, then about 54 s after the lock fix. SUPL never
  connected; the first reference cell sent to the HAL is all zeros. The bind mounts end at the next reboot.
  `docs/gnss-broadcom.md`; modules in the root AGENTS.
- 29/12/2026 — GPS reference cell: PHONE0 (the powered-down physical SIM) reports a registered UMTS cell 000/000 and
  the GNSS code preferred it, so the chip never got a usable cell. With the owner's approval the phone's services.jar
  was patched (`getCidFromCellIdentity` refuses MCC missing/000), bind-mounted with the gps_debug.conf in init's mount
  namespace and the zygote restarted (boot completed, no new errors): reference cell type 4 with real values, gpsd
  opened an HTTP connection to the Broadcom server, TTFF 2.6 s after clearing the aiding data at a window, then 1.96
  and 1.76 s. The mounts end at the next reboot. Module in the root AGENTS.
- 29/12/2026 — eSIM switch: the Settings switch could not turn the eSIM off (TeleService returned -1).
  With the owner's approval a test build of the new hyos_esim ran as root: `--to-psim` (0x21, 0x11,
  0x20) put slot 2 on the empty tray (`ril.simslottype2=0`, ABSENT, TIM gone), `--to-esim` brought the
  eSIM back (LOADED, TIM voice and data in LTE after ~9 s). Test binary removed. Code in the root AGENTS.
- 29/12/2026 — "Adaptive refresh rate Pro" traced (PWM/DC dimming switch of nezha; no hardware behind it
  here, `mimotion_pwm_enable` was 1) and hidden in a module. Edge suppression: with the owner's approval
  `set_grip_data,1,60,200,200,1600` was written live to the sec_ts cmd node (accepted, the owner confirmed
  that touches near both edges were ignored), then `set_grip_data,1,60,0,0,0`; the USB link dropped once
  in between. Modules and HAL in the root AGENTS; the Settings option waits for a build.
- 29/12/2026 — **0.4.5 built locally** (owner's request: build on the PC, incremental from the 0.4.4 the
  phone runs). Started at commit `c9bd020` in a visible window:
  - Steps: 0.4.4 base from the Actions run 52193131423 full OTA (`scripts/ota_base.sh --zip`, the 8 images
    matching that build's hashes, `ro.hyos.timestamp` 1798421246 checked on the phone), then deps, nezha,
    extract, blobs, kernel, port, images and package.
  - The scripts changed during the run (`31f0b2a`, `b2bcfa5`, `84dd4d5`) were swapped by atomic rename.
    The port had already applied the LPA through `lpa_global.sh`; the new blob path gives the same bytes.
  - First local S20+ build, everything downloaded from zero (~37 GB). Recovery ZIP at 16:05.
  - The OTA step filled the 223 GB D: drive with the WSL disk at 16:46 and the VM died. Recovered:
    65 GB of reproducible data deleted, VHDX compacted 223 → 149 GB, OTA step rerun with a D: watchdog
    (procedure in the maintainer notes). Done at 20:42.
  - Outputs (SHA-256): recovery ZIP `HyOS990_S20Plus_20261229.zip` `4ab31f99…e5e3` (also in the Drive
    folder); full OTA `HyOS990_y2slte_0.4.5_ota.zip` (5.9 GB) `9ce9139b…a00c`; incremental
    `HyOS990_y2slte_0.4.5_from_0.4.4_ota.zip` (105.7 MB, `base_release=no`: only for devices on that
    0.4.4 artifact) `15d8ed0e…2e2b`; kernel ZIP `7a3bf24f…6e33`.
  - Contains the 29/12 fixes: kswapd watermark, GNSS orbit data, lock files and reference cell, eSIM
    Settings switch, PWM switch hidden, edge suppression. Not installed yet.
- 29/12/2026 — **0.4.5 installed** (owner's approval) from the local incremental: pushed to
  `/data/ota_package/` (SHA-256 checked on the phone), applied with `update_engine_client` (offset 769,
  the four payload headers of `ota_info_from_0.4.4.txt`): `kSuccess` in 160 s. The postinstall ran this time
  (`hyos_kernel_slot: kernel for slot b written to prism`, the 0.4.4 OTA had none). The owner rebooted: slot
  `_b`, `ro.hyos.version` 0.4.5, timestamp 1798569343, merge done (`Update state: none`).
  Read-only checks after the boot: `watermark_scale_factor` 200; both `*.pipe.to_jni.lock` files system:system
  0660 (created at 23:02); `lto2.dat` downloaded again one minute after the boot (179659 bytes, PSDS server in
  gps_debug.conf); `ro.vendor.touchfeature.type` 247 (edge bit 0x4 set); `ro.display.enable_pwm_switch` false;
  eSIM on slot 2 LOADED. Still to test by the owner: the edge option in Settings (and the HAL `edge:` log), the
  eSIM switch off/on in Settings, and a GPS fix (reference cell).
- 29/12/2026 — Edge option missing on 0.4.5 (owner). Read as root: `ro.vendor.touchfeature.type` 247 from the
  nezha ODM (bit `0x40`, `shouldRemoveEdgeSettings`, hides it), the vendor module's 4 overridden; the earlier
  "unset" was a denied non-root `getprop`. Fixed in the port (`devices/y2s/port/odm/Edge touch suppression`,
  247 to 183); not built.
- 29-30/12/2026 — With 183 set live (owner's approval, `resetprop`) the option was still missing: Settings was denied
  the property (`vendor_default_prop` on the LineageOS vendor), and so was system_server at boot. With a temporary
  `ksud sepolicy patch` (system_app and system_server read `vendor_default_prop`) and a zygote restart (owner's
  approval) the option appeared, its screen opened (it crashed before the restart) and the levels reached sec_ts
  (default `set_grip_data,1,35,0,0,0`, custom `set_grip_data,1,64,1,1,0`); the owner felt no difference on plain
  taps, as expected (condition zones). The touch feature module now labels the properties with nezha's
  `vendor_touchfeature_prop`; not built. The live rule and value end at the next reboot.
- 30/12/2026 — eSIM switch did nothing on 0.4.5 (owner): init had dropped the vendor rc triggers ("unexported
  property trigger", 0.4.5 boot log). Moved to the system rc of `system/eSIM switch triggers`. Live test with a
  root loop standing in for the rc (owner's approval): off and on from Settings both switched slot 2 in 3 s and
  Settings confirmed. Not built.
- 30/12/2026 — Field check after a day away from home (owner), read-only collection 23 h after the 0.4.5 boot
  (`docs/field-check-20261230.md`): no tombstone or ANR, GPS mean first fix 6.1 s over 43 fixes, battery mostly
  use (TikTok, 7 h of Spotify over Bluetooth, 930 MB of mobile data). A 64 min data stall (11:54 to 12:58) on
  great LTE signal was the carrier's cell; the 16 radio power-offs were the owner's airplane mode. Found:
  `com.android.se` crashing at every boot (eSE-only vendor) with com.miui.tsmclient's jobs hanging, the face
  engine log flood, the CN network validation servers, a saved common-name hotspot failing authentication.
- 30/12/2026 — Live tests (owner's approval): `dumpsys deviceidle whitelist +com.android.se` and `am startservice`
  started the SecureElement service and tsmclient's job ended by itself; `setprop log.tag.sec_fr_*=W` (five tags)
  left the face unlock unchanged with 168 lines for a scan. Both are in the port now (`port/system/Secure element
  background start`, face module props); not built. The allowlist entry added live stays in
  `/data/system/deviceidle.xml` (harmless once the sysconfig ships); the log tags end at the next reboot.
- 31/12/2026 — One-boot test kernel with patch `0036` (sec_fr kernel log rate limit), built locally on the 0.4.5
  tree: `out/diagnostics/tzdev-0036/test_boot_0036.img` (`ce386d92…`, Image `186ed28f…`, 0.4.5 slot image
  `c7f36603…` with the running device tree as raw dtb) in `/cache/shitbootloader/test_boot.img` after checking slot
  `_b` confirmed (misc `9f`); booted with `sbl.test=1` (owner's approval). This was also the first start of the
  0.4.5 loader written to `boot` (`kernel_trial` slot `_b`, not started by a test kernel: the trial runs at the next
  normal start). Live with `ksud sepolicy patch`: cameraserver find/call on `vendor.perfservice` and
  `hal_camera_default` `sys_nice`; six face `log.tag` props at `W`. Results: six face unlocks authenticated in 0.6 to
  1.4 s, about 170 face process lines each (no `FaceServiceCallback`), 160 `sec_fr` kernel lines and 1061 dropped;
  the camera (lenses 0, 2, 4) took a photo with no `sys_nice` or perfservice denial. In the port: the log tag, the
  patch, `sys_nice`, and a `dontaudit` (not the allow) for the perfservice lookup, as on nezha. The next reboot
  returns to the 0.4.5 kernel; the live rules and tags end there.
- 31/12/2026 — Live tests (owner's approval) for `port/product/AOSP network validation` and the tsmclient debloat:
  KernelSU module `hyos990_netvalidation_test` (`out/diagnostics/networkstack-aosp/ksu-module.zip`, version 2: the
  overlay bind mounted over `/product/overlay/NetworkStackOverlay.apk` from `post-fs-data.sh`, because the module's
  `/product` mount sits below the `mi_ext` overlayfs of `/product/overlay`) and `pm uninstall -k --user 0
  com.miui.tsmclient`. Results: overlay `9ee9d502…` enabled, Wi-Fi and TIM data validated through
  `connectivitycheck.gstatic.com`/`www.google.com` (HTTP 178/310 ms, HTTPS 659/535 ms); no crash; NFC settings
  fine; payment service Google Pay. Two reboots (the first one also ended the `0036` test kernel and was the
  first start of the 0.4.5 loader). **Remove the KernelSU module after the next build** (`ksud module uninstall
  hyos990_netvalidation_test`, reboot); tsmclient may come back for user 0 at a reboot until the build removes it.
- 31/12/2026 — 0.4.6 built locally (owner's request; `e6c40f5`, 18:55 to 20:47, log
  `out/logs/local-y2slte/build-0.4.6.log`), timestamp `1798756178`. The incremental base is the local 0.4.5 full OTA
  ZIP (never published; stamp `1798569343` matches the phone), so `ota_info_from_0.4.5.txt` says `base_release=no`:
  the incremental (84.5 MB) serves this phone only. Recovery ZIP `HyOS990_S20Plus_20261231.zip` (`fab49e94…`), full
  OTA 5.9 GB. Checked in the port: version stamp, no `MITSMClient`, `NetworkStackOverlay.apk` without the CN URLs,
  the nine face/NPU `log.tag` props, `sys_nice` and the perfservice `dontaudit` in `vendor_sepolicy.cil`,
  `ro.vendor.touchfeature.type=183` with `vendor_touchfeature_prop`, `hyos990-secure-element.xml`,
  `hyos990-esim-switch.rc`; the kernel was not rebuilt (Image `186ed28f…`, the `0036` test kernel). Not installed yet.
- 01/01/2027 — **0.4.6 installed** (owner's approval) from the local incremental: pushed to `/data/ota_package/`
  (`e82ab41e…` checked on the phone), applied with `update_engine_client` (offset 768, the four payload headers of
  `ota_info_from_0.4.5.txt`): `kSuccess` in 147 s; the postinstall wrote `boot_a.img` to prism. The KernelSU module
  `hyos990_netvalidation_test` was marked for removal before the reboot and is gone. The owner rebooted: slot `_a`,
  `ro.hyos.version` 0.4.6, timestamp 1798756178, merge done (`Update state: none`). Read-only checks: no
  `com.miui.tsmclient`; Wi-Fi and mobile data validated through `connectivitycheck.gstatic.com`/`www.google.com` from
  the image itself; `ro.vendor.touchfeature.type` 183. Owner tests on this build: the edge setting and the eSIM off/on
  switch in Settings work; face unlock with the log tags still to check.
- 01/01/2027 — Color changes checked live (owner changed scheme, temperature and reading mode; read-only monitor):
  color mode 3, saturation 1.0, identity SurfaceFlinger matrix the whole time; the HAL set the mDNIe (`mode <- 4/2`,
  temperature mode 23, reading mode `night_mode` 1..6). Composition went to the GPU only twice for under a second
  (screen animations). The new base `product/No boosted color mode` changes nothing resolved here.
