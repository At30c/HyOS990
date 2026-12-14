# HyOS990 beta: what works and what does not

HyperOS 4 (Android 17) for the Samsung Galaxy S20+ LTE (SM-G985F, `y2slte`), on the LineageOS 24.0
vendor and kernel. Current version: **0.2.9** (through the Updater; fresh installs start from the 0.2.2 ZIP below and update from there). Install guide: [docs/install.md](install.md).
Downloads: [beta 0.2.2 folder](https://gofile.io/d/dQycO1N9) (ROM ZIP, OrangeFox Odin package, `SHA256SUMS`).
Report bugs in the [Issues](https://github.com/At30c/HyOS990/issues).

SHA-256 of the beta 0.2.2 files (check them against this page, not only the copy in the folder):

```
f4774b32e92adb57e8ab9ae283c7ed7d533220a516590ec891d428e716e0b792  HyOS990_y2slte_20261130.zip
1d9ad125acb894b3b4727477c509290b70e297f187f80839fcb3d84bf8c5e553  OrangeFox_y2slte_recovery.tar
```

**This beta is only for the S20+ LTE (SM-G985F).** There is no build for the S20+ 5G (SM-G986B,
`y2s`) or any other model yet, and the installer refuses other devices.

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
- Hardware video decoding (Exynos OMX).
- Root through KernelSU-Next (only for apps you allow in its Manager).
- Xiaomi camera app (since 0.2.9, tested and confirmed on the device): live preview, photos with
  the frame watermark, tap to focus, zoom up to 8x, exposure, video recording at 720p, 1080p and
  4K, at 30 and 60 fps, with sound.
- Camera in third-party apps (WhatsApp and others).
- GPS.
- Banking apps.
- Mobile data on a physical SIM, hotspot and wired headphones.

## Does not work or is incomplete

- **Xiaomi camera app** (since 0.2.9, first version): still incomplete, see "Works" for what
  was tested. Not working yet: zoom past 8x (telephoto), the beauty effect and Xiaomi's photo
  processing (night, HDR, portrait blur, multi-frame); the 0.6x ultra-wide works. 4K at 60 fps drops some
  frames (the phone gets hot). Filters are not tested yet.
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
- **Double tap to wake**: 0.2.7 fixes it stopping at random (the touch low-power sensitivity is now set on every screen-off); confirmed working on the S20+ LTE (04/12/2026).
- **Fingerprint after updating from 0.2.4 or older**: 0.2.5 and later use a new fingerprint
  driver (HAL), which Android sees as a new sensor. This has two known effects:
  - Banking apps and other apps that use biometrics ask you to log in again, once. This is the
    expected Android safety behavior, not a bug.
  - Enrolling another fingerprint may fail at once with "could not, try again" (reported on
    03/12/2026). Fixed in 0.2.8: the reader now recalibrates for the current
    temperature before an enrollment. Your existing fingerprint keeps working.
- Incremental updates: the Updater supports them, but for now each update downloads the full
  system (about 6 GB).

## Not checked yet

Please report how all camera lenses (wide, ultra-wide, telephoto) and video recording behave in
third-party camera apps.

## Before you install

- Unlocking the bootloader trips Knox for good and erases the phone.
- This is a beta: keep backups, and expect bugs.
