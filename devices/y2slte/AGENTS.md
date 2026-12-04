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
