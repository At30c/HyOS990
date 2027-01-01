# Installing HyOS990

Guide for testers. HyOS990 is an unofficial HyperOS port for the Samsung Galaxy S20+, built on the
LineageOS 24.0 vendor. It is a beta: expect bugs, keep backups, and read the whole guide before
starting.

**Everything on the phone is erased** (bootloader unlock, Format Data). Unlocking the bootloader
also trips Knox permanently (Samsung Pay, Secure Folder and other Knox features stop working, even
after going back to stock).

## Supported devices

| Model | Codename | Status |
|---|---|---|
| Galaxy S20+ LTE, SM-G985F | `y2slte` | Tested |
| Galaxy S20+ 5G, SM-G986B | `y2s` | Same ROM since 0.3.3, never tested on this phone; talk to the project before installing |

Only the Exynos models. The Snapdragon models (SM-G986U, SM-G9860 and others) are not supported:
the installer checks the model and refuses other devices.

## What you need

- A computer with Odin 3.14 or newer (Windows) or Heimdall (Linux, macOS; `odin4` is not
  recommended, it failed in our tests), Samsung USB drivers on Windows, `adb` (Android
  platform-tools) and a good USB cable.
- The files of the [download folder](https://drive.google.com/drive/folders/1fqvnvvxna57jMBTa98ETkel2zk36r5rT) (both models; after the install the Updater offers
  each new version). The folder always has the current files; take the ones named below:
  - `OrangeFox_<device>_recovery.tar` for Odin (OrangeFox recovery, the `vbmeta.img` with verification disabled and a
    small `cache.img` that boots the recovery after the flash), or `OrangeFox_<device>_recovery.img` alone for
    Heimdall; `<device>` is `y2slte` (LTE) or `y2s` (5G), and each phone needs its own;
  - `HyOS990_S20Plus_<date>.zip`, the one with the newest date (full ROM, one for both models, installed from the
    recovery; use its real name in the commands below);
  - check them against `SHA256SUMS` in the folder and the values in [beta-status.md](beta-status.md) before flashing
    (`sha256sum FILE` on Linux/macOS, `certutil -hashfile FILE SHA256` on Windows);
  - optionally the `KernelSU_Next_...-release.apk`, the KernelSU-Next Manager build that matches the ROM's kernel (root; source:
    [KernelSU-Next at aa235b99](https://github.com/KernelSU-Next/KernelSU-Next/tree/aa235b99574b5b349cdb4980bcb98fd58e6abb28), GPL-3.0).
  The files with `f41` in the name are for the Galaxy M21s/F41, not the S20+. Do not use the older 0.3.0 full ZIP:
  its installer stops with "parse errors".
- The Samsung firmware for your model and region, in case you want to go back (see the last
  section). Download it before you start.
- A backup of everything on the phone: photos, chats, 2FA apps, eSIM QR codes or carrier
  instructions.
- Battery above 60%.

## 1. Unlock the bootloader

1. Settings → About phone → Software information: tap **Build number** seven times.
2. Settings → Developer options: enable **OEM unlocking**. If the option is missing, connect to the
   internet, check for system updates, and wait; it can take up to a week on some units.
3. Power off. Hold **Volume up + Volume down** and connect the USB cable to the computer: the
   warning screen of Download mode appears.
4. **Long-press Volume up** to enter the unlock screen and confirm with **Volume up**. The phone
   erases itself and reboots.
5. Go through the Samsung setup quickly (no need to sign in), connect to the internet, and check
   that **OEM unlocking** is still on and greyed out in Developer options.

In Download mode the screen must now show `OEM LOCK: OFF` (sometimes `OEM LOCK: OFF (U)`). If it
shows `KG STATE: Prenormal` or Odin fails with "Only official released binaries are allowed", stay
on the Samsung firmware, keep it online for a while and check again.

## 2. Flash the recovery (OrangeFox)

The steps are the same on both models; only the recovery file changes, because it carries the
device trees of its model. The ROM ZIP is one for both and picks the right DTBO by itself.

| Phone | Recovery package |
|---|---|
| S20+ LTE, SM-G985F | `OrangeFox_y2slte_recovery.tar` |
| S20+ 5G, SM-G986B | `OrangeFox_y2s_recovery.tar` (not tested on a phone yet) |

1. Power off, enter Download mode again (Volume up + Volume down while connecting the cable, then a
   short press of Volume up to continue).
2. Odin: put `OrangeFox_<device>_recovery.tar` in the **AP** slot, **keep Auto Reboot enabled**,
   press Start. The package holds `recovery.img`, `vbmeta.img` and a small `cache.img` with a
   recovery command, so the phone reboots straight into OrangeFox after the flash.
   Heimdall/odin4 users: flash `recovery.img` to `RECOVERY`, `vbmeta.img` to `VBMETA` and
   `cache.img` to `CACHE`, then reboot.
3. Wait for OrangeFox to appear. If the phone shows the Samsung boot instead, hold **Volume down +
   Side button** until the screen goes black, then immediately **Volume up + Side button** (keep
   the cable connected) until OrangeFox appears.

If the phone boots the Samsung system instead, the stock firmware replaces the custom recovery on
its first boot: flash the recovery again and go straight into it.

The `vbmeta.img` is the Samsung one with verification disabled (flags 3); without it the bootloader
refuses the custom recovery and the HyOS990 images. The ROM ZIP writes the same vbmeta again.

## 3. Install HyOS990

The order matters; it is the one validated on the device.

1. In OrangeFox: **Menu → Manage partitions → Data → Format Data**, type `yes`. This removes the
   Samsung encryption, which the recovery cannot read.
2. Reboot to the recovery (**Menu → Reboot → Recovery**), so `/data` is mounted again.
3. Send the ZIP from the computer. Either:
   - **Menu → ADB sideload** in OrangeFox, swipe, then `adb sideload HyOS990_S20Plus_<date>.zip`
     on the computer (recommended; it installs directly, skip step 4). The computer shows the
     progress stopping around 47% when the installer is done: that is normal for this kind of
     package, check the result on the phone; or
   - `adb push HyOS990_S20Plus_<date>.zip /sdcard/`, then step 4; or
   - copy it to the internal storage with the file manager of the computer (MTP), then step 4.
     MTP needs the OrangeFox package with SHA-256 `1d9ad125…e553` or newer; the earlier one hung at
     0%.
4. Install the ZIP (**Files**, tap it, swipe). The installer recreates the dynamic partitions in the
   A/B layout (slot `_a`), writes the system images, vbmeta, boot and dtbo. It takes several
   minutes.
5. **Format Data** again (type `yes`). HyOS990 encrypts `/data` itself on the first boot (file-based
   plus metadata encryption) and needs it empty. This also deletes the ZIP you copied.
6. **Reboot → System**.

The first boot takes 3 to 10 minutes (encryption and app optimisation). Do not interrupt it.

If the installer stops with **E1002**, the recovery is an old build that doubles the A/B partition
suffix; use the recovery from the same release. Nothing was written in that case.

## 4. After the first boot

- **USB debugging** is authenticated: accept the computer's key on the phone the first time.
- **Root**: the kernel includes KernelSU-Next. Root is only granted to apps you allow in the
  KernelSU-Next Manager (install the APK from the download folder). If you do not want root, do not
  install the Manager.
- **Logs**: the kernel keeps its own boot logs in `/cache/hyos990-logs` (last boots only, kernel
  messages, no personal data). They help with bug reports.
- **eSIM**: Settings → SIM cards → enable eSIM, then manage the profiles there. Mobile data on the
  eSIM is a known open issue.

## 5. Updates

HyOS990 updates through the system updater (Settings → About phone → version → check for updates),
as a virtual A/B update: it downloads the system (about 6 GB for a full update; an incremental one
when your version has one), writes it to the other slot in the background and asks to reboot. The
phone keeps working while it installs. What changed in each version: [changelog](changelog.md).

- After the update reboot, the system finishes merging the update for a few minutes. In one test
  the phone rebooted once during that merge and then finished normally; if it happens to you, let
  it boot and report it.
- **Do not Format Data or flash anything from the recovery while an update is pending or merging**
  (between the update reboot and a few minutes after it): the new system would no longer boot.
- System updates also update the kernel: each update stores its kernel next to the system slot, and
  the ShitBootloader loader in the boot partition starts the kernel of the active slot (and goes
  back to the previous slot if a new one fails to boot twice).
- Keep the phone cool while an update installs (not in a hot car, not charging under a case):
  until the next update, heavy load can make it shut down from heat (see the known issues in
  [beta-status.md](beta-status.md)).

Installing a newer full ZIP from the recovery over HyOS990 also works and keeps the data: the
installer does not touch `/data`, it only resets the slot to `_a`. Do it only with no update pending
or merging, and make a backup first. Format Data is only needed when the release notes say so.

## 6. Reporting bugs

Report in the [Issues](https://github.com/At30c/HyOS990/issues) of the project (or the channel given in
the release notes), with:

- the HyOS990 version (Settings → About phone, or `adb shell getprop ro.hyos.version`);
- what you did and what happened, and whether it happens again;
- logs: `adb logcat -d > logcat.txt` right after the problem, and for reboots or boot problems the
  folders `/cache/hyos990-logs` and `/cache/shitbootloader/logs` (copy them from OrangeFox, or with
  root).

## 7. Going back to the Samsung firmware

**Not tested yet on a device; follow at your own risk.** The Samsung firmware rewrites everything
HyOS990 changed (`super` with its partition table, boot, dtbo, vbmeta, recovery) and the CSC file
erases `/data`.

1. Download the full firmware for your model and region (for example with samloader or Frija):
   the package has `BL`, `AP`, `CP`, `CSC` and `HOME_CSC` files.
2. Enter Download mode (Volume up + Volume down while connecting the cable).
3. Odin: load `BL`, `AP`, `CP` and **`CSC`** (not `HOME_CSC`: the full CSC repartitions and wipes,
   which is needed after HyOS990). Keep Auto Reboot enabled and press Start.
4. The phone reboots into the Samsung system and erases itself. The first boot can take a while.

If it bootloops after flashing, enter the stock recovery (Volume up + Side button with the cable
connected) and choose **Wipe data/factory reset**.

Do not lock the bootloader again unless the phone runs the unmodified Samsung firmware and has
booted it successfully: locking with anything custom on it can leave the phone unbootable. Knox
stays tripped either way.
