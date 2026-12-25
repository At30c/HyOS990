# HyOS990 beta: what works and what does not

HyperOS 4 (Android 17) for the Samsung Galaxy S20+ LTE (SM-G985F, `y2slte`) and, untested, the S20+ 5G (SM-G986B, `y2s`),
on the LineageOS 24.0 vendor and kernel. Current version: **0.4.3** (24/12/2026). The full ZIP for a fresh install is 0.4.3 too
(`HyOS990_S20Plus_20261224.zip`); later versions come through the Updater.
Install guide: [docs/install.md](install.md). Changes per version: [docs/changelog.md](changelog.md). Report bugs in the
[Issues](https://github.com/At30c/HyOS990/issues).

Downloads for a fresh install: [folder](https://drive.google.com/drive/folders/1fqvnvvxna57jMBTa98ETkel2zk36r5rT). Check them against
these SHA-256 values, not only the copy next to the files:

```
1951729c914851c871fad5400a8b5dac3a8f3421b1ca3a83323b331009365316  HyOS990_S20Plus_20261224.zip
787a91172e50fb60430cff55b4c75e3f6f24d62b5b13c7e4e3c927d8b47c0a92  OrangeFox_y2slte_recovery.tar
374ff3fd7b2ec6afc9d1677fdefadfdf31eb19a0ff347fc234d01d6f6a979908  OrangeFox_y2slte_recovery.img
f4cfc37c329137e135ca98f76809a8fb10640628d469d0bd7f81edc6c91e3f71  OrangeFox_y2s_recovery.tar
d51217c614186a0575ddc4e5d9efaa026f313c8b04320636368392bb636abeaf  OrangeFox_y2s_recovery.img
1807088573c9e6e2c42b253f750a5eab88c7e2d20c2aba9b6fbae6c7a8eb2e95  KernelSU_Next_v3.4.2-199-gaa235b99_33554-release.apk
```

Phones already on HyOS990 update through the Updater (Settings → About phone → check for updates). The full ZIP was
installed from the recovery over 0.3.2 with the data kept; a clean install with it (Format Data) was not tested yet. Do
not use the older 0.3.0 full ZIP, whose installer stops with "parse errors".

**The S20+ 5G (SM-G986B) has never run this ROM.** It gets the same ROM and its own recovery; we are looking for a
tester. Other models are refused by the installer.

## Works

- Boot, setup, Xiaomi launcher, HyperOS animations and blur.
- Encryption of `/data` (file-based plus metadata), with a PIN/password; the OrangeFox recovery of
  the project can decrypt it.
- System updates through the HyperOS Updater (virtual A/B: installs in the background, one
  reboot).
- Display: 1440p and 1080p, 120 Hz, brightness, reading mode, black and white, warm/cool color
  scheme, Samsung punch-hole with the dynamic island.
- Ultrasonic in-display fingerprint (enroll and unlock).
- Wi-Fi, including networks that offer WPA3 and WPA2/WPA3 mixed ones such as phone hotspots
  (they did not connect up to 0.2.7; fixed in 0.2.8).
- Calls on the physical SIM; eSIM profiles managed from Settings (Xiaomi LPA); disabling the
  physical SIM.
- Audio: speaker, microphone, sound recorder, Bluetooth audio.
- Dolby Atmos in the HyperOS sound settings (on the Samsung Dolby); since 0.2.8 it stays as you
  left it after a reboot.
- Battery protection (charge limit at 80%) and reverse wireless charging (PowerShare).
- HyperOS app freezer (Greeze) and performance boost.
- Hardware video decoding and recording (Exynos codecs; since 0.4.3 4K at 60 fps records at 59.5 fps, up to 0.4.2
  recording fell back to a slow software encoder).
- Root through KernelSU-Next (only for apps you allow in its Manager).
- Xiaomi camera app (since 0.2.9, tested and confirmed on the device): live preview, photos with
  the frame watermark, tap to focus, zoom (up to 16x since 0.3.0), exposure, video recording at
  720p, 1080p and 4K, at 30 and 60 fps, with sound.
  Since 0.4.3: night photos on the main camera, automatic HDR ("HDR A"), multi-frame photos aligned on the Exynos
  warp hardware, and zoomed photos that no longer close the camera.
- Gboard as the system keyboard (since 0.4.3), with the HyperOS keyboard bar (keyboard switch and clipboard).
- Cast (Miracast screen casting from HyperOS), with sound, since 0.3.0.
- Camera in third-party apps (WhatsApp and others).
- GPS.
- Banking apps.
- Mobile data on a physical SIM, hotspot and wired headphones.

## Does not work or is incomplete

- **Xiaomi camera app** (since 0.2.9): still incomplete, see "Works" for what was tested. Not
  working yet: the 0.6x ultra-wide button, the beauty effect and the portrait blur; switching lenses while zooming may shift the framing. 4K at
  60 fps drops some frames (the phone gets hot). Filters are not tested yet.
  Night and zoomed photos are merged from processed frames (the Samsung driver cannot give the RAW burst Xiaomi uses).
- **Keyboards after an update to 0.4.3**: Baidu and iFlytek (and Xiaomi Type, if the Xiaomi store had updated it)
  stay installed and one of them may become the keyboard; pick Gboard in the keyboard settings or uninstall them.
  0.4.4 removes them.
- **NFC**: turns on and reads cards (MIFARE Classic and a bank card in NFC Tools, 04/12/2026). A
  bank card held still is re-detected about once a second in NFC Tools. NDEF tags and contactless
  payments are not confirmed yet.
- **Play Integrity** fails, so DRM drops to Widevine L3 (Netflix and other streaming apps play in
  low resolution). To be looked at.
- **Android Auto**: not available, because the HyperOS base is the China ROM, not the global one.
- **eSIM**: loses the network every now and then, and mobile data on it still fails (voice works
  while it is registered). To be debugged.
- **IMS**: no VoLTE, VoWiFi or video calls (the HyperOS IMS is Qualcomm-only).
- **Software codecs removed with the LineageOS vendor**: APE, QCELP, WMA, WMV, Dolby AC-4 and
  E-AC-3 audio/video formats.
- **AV1 video** decodes in software only (slower in some apps).
- **Always-on display** may light up by itself in some cases (under investigation).
- **Camera may restart the phone (0.4.2 and 0.4.3)**: now and then, a few seconds after the rear camera opens, the phone
  restarts by itself (the image processor writes past a buffer). Fixed in 0.4.4; until then, reopen the camera after the
  restart.
- **Double tap to wake**: 0.2.7 fixes it stopping at random (the touch low-power sensitivity is now set on every screen-off); confirmed working on the S20+ LTE (04/12/2026).
- **Fingerprint after updating from 0.2.4 or older**: 0.2.5 and later use a new fingerprint
  driver (HAL), which Android sees as a new sensor. This has two known effects:
  - Banking apps and other apps that use biometrics ask you to log in again, once. This is the
    expected Android safety behavior, not a bug.
  - Enrolling another fingerprint may fail at once with "could not, try again" (reported on
    03/12/2026). Fixed in 0.2.8: the reader now recalibrates for the current
    temperature before an enrollment. Your existing fingerprint keeps working.
- Incremental updates: the Updater offers them. 0.4.3 from 0.3.3 is 674 MB; 0.3.2 from 0.3.1 is 24 MB (0.3.1 from
  0.3.0 was 227 MB); from older versions it is the full 6.1 GB package. Fixed in 0.3.1: random shutdowns from heat and the Dolby Atmos crash after a
  reboot.

## Not checked yet

Please report how all camera lenses (wide, ultra-wide, telephoto) and video recording behave in
third-party camera apps.

## Before you install

- Unlocking the bootloader trips Knox for good and erases the phone.
- This is a beta: keep backups, and expect bugs.
