# Public beta readiness

Checklist written on 29/11/2026, after the user asked whether HyOS990 could be opened to the
public as a beta. Status as of that date; update the boxes as items close. Order: blockers first,
then a closed beta with a few testers, then the public one.

## 1. Security (blockers)

- [~] **Private release keys.** Generated on 29/11/2026 (`scripts/release_keys.sh`, `~/.hyos990-keys`,
      platform `c68b5482…`, OTA `6978de7b…`) and wired into the signing scripts, the OTA
      certificate module and the OrangeFox repack; 0.2.0 and 0.2.1 built from base with them,
      installed (Format Data) and updated by OTA with them on 29/11. Pending: an encrypted backup
      by the user (losing the keys ends OTA updates for installed devices). Before: Everything is signed with the public AOSP test keys in
      `security/`: `aosp_platform` (system apps and jars, `scripts/sign_apk.sh`), `aosp_testkey`
      (OTA payload, `scripts/ota_payload.sh`, trusted through
      `port/system/OTA payload certificate`) and `avb/testkey_rsa4096.pem` (AVB, `scripts/avb.sh`;
      also the OrangeFox image). Anyone can sign an OTA payload the device installs or an app with
      platform permissions. Generate private keys kept outside any public repository, switch the
      scripts and modules to them, and re-sign. The Updater protection in `services.jar` (modified
      system apps can only be updated with the project key) only means something with a private
      key.
- [x] **Authenticated ADB.** `system/Temporary debugging` disabled on 29/11/2026; checked on the
      device with 0.2.0 and 0.2.1: `ro.adb.secure=1`, the computer key must be accepted. Before: `port/system/Temporary debugging` is still enabled and sets
      `ro.adb.secure=0` (checked on the device: `getprop ro.adb.secure` = 0): any computer on the
      cable gets a shell without authorization. Disable the module for release builds.
- [~] **Root disclosure.** Stated in `docs/install.md` (root only for apps allowed in the
      KernelSU-Next Manager); still to decide whether a no-root kernel variant is offered.
- [x] SELinux enforcing (checked on the device).
- [~] Kernel log collector on CACHE (`hyos990-logs`) mentioned in `docs/install.md`; a review of
      exactly what it keeps is still pending.

## 2. Licenses (blockers)

- [x] **Kernel source.** `At30c/HyOS990-kernel` made public on 29/11/2026 (user decision), default
      branch `lineage` = the LineageOS kernel at `97369af7bbd6` plus one commit per
      `patches/kernel/lineage` patch, with `HYOS990.md` crediting LineageOS; keep it in sync with the
      series for every released kernel. Original item: GPL-2.0 requires the source of the distributed
      kernel; the repository was private. Publish the exact tree and patch
      series (LineageOS kernel plus `patches/kernel/lineage`, KernelSU-Next is GPL too) for every
      released kernel, with the build configuration.
- [ ] **Project sources and credits.** Our scripts are GPL-3.0-or-later and the patches carry
      their authorship; publish the repository (or the parts that ship) and keep the credits of
      UN1CA, ExtremeKRNL, LineageOS, rhythmcache/payload_packer and others.
- [x] **Proprietary software (user decision, 29/11/2026).** Accepted as in other custom ROMs built
      from proprietary firmware (UN1CA is the user's example). Original item: The ROM redistributes Xiaomi HyperOS
      system images and Samsung vendor blobs, both proprietary, and uses the HyperOS, Xiaomi and
      Samsung names. Common in porting communities, but a real legal risk; decide how the project
      is presented (name, wording, what is hosted where).

## 3. Quality and scope

- [ ] **Devices.** Only y2slte (SM-G985F hardware, SM-G986B base) was tested on a device. y2s
      (5G) needs at least one tester before it is offered; other variants (Snapdragon models) are
      not supported and must be refused by the installer.
- [x] **Clean release build.** 0.2.0 and 0.2.1 rebuilt from `base` on 29/11/2026 (LineageOS vendor
      base, private keys).
- [ ] **Known open items.** eSIM data, HDR10+ panel confirmation, Dolby with the installed vendor,
      phantom notifications (AOD edge glow from voicemail re-posts, fixed, `docs/phantom-notifications.md`), Google login (open since 19/11), the
      untested modules listed in AGENTS.
- [~] **Smoke test per build.** 0.2.1 automatic part on 29/11/2026 (`out/device-check/20261129T232509Z`):
      35 pass, 0 fail, 3 warn (19 distinct AVC denials, top `system_app` reading `vendor_hwc_prop`;
      `com.android.se` crashing 5 times with BackgroundServiceStartNotAllowedException when recreated
      in the background; `iorapd`/`traced` restarting). Free RAM low (80 MB, swap 0.9 GB, kswapd
      busy, load average ~17 with the CPU mostly idle). Manual part pending with the user. Original
      item: `scripts/device_check.sh` with zero FAIL, plus calls, SMS, data,
      Wi-Fi, Bluetooth audio, camera, fingerprint, charging and the OTA path.

## 4. Installation and updates

- [~] **Install guide.** Written on 29/11/2026: `docs/install.md` (bootloader unlock, OrangeFox +
      vbmeta through Odin, Format Data / install / Format Data, first boot, root and logs, updates
      and the no-wipe-during-merge rule, bug reports). Needs from the release: an Odin
      `OrangeFox_<device>_recovery.tar` with `recovery.img` and the flags-3 `vbmeta.img`, and the
      KernelSU-Next Manager APK; a review by a first tester.
- [~] **Way back to stock.** Procedure written in `docs/install.md` (Odin with BL/AP/CP and the full
      CSC, which rewrites super and wipes data); not tested on a device yet (it erases the phone).
- [ ] **OrangeFox release.** Commit the decryption work (stage 1 and 2 validated on 29/11), build
      it in CI and publish it with the ROM.
- [x] **First real OTA.** Done on 29/11/2026: 0.2.1 published as latest and installed through the
      Updater from a clean 0.2.0 (success message shown, merge completed); one intermittent kernel
      panic during the merge, not reproduced (`docs/virtual-ab.md`). Original item: publish a release to `At30c/HyOS990-OTA` with the A/B OTA ZIP and test
      the update through the Updater from the previous public build, including the success
      message after the reboot (the A/B path itself was validated with a local test release).
- [~] **Support channel and bug reports.** The user already has a support channel (29/11/2026);
      bug report contents in `docs/install.md`; the release notes must name the channel. Original item: Where testers report problems and which logs to send
      (`device_check.sh` report, logcat).
