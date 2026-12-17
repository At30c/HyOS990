# HyOS990 beta: what works and what does not

HyperOS 4 (Android 17) for the Samsung Galaxy S20+ LTE (SM-G985F, `y2slte`), on the LineageOS 24.0
vendor and kernel. Current version: **0.3.0** (15/12/2026). Install guide: [docs/install.md](install.md).
Changes per version: [docs/changelog.md](changelog.md). Report bugs in the
[Issues](https://github.com/At30c/HyOS990/issues).

Downloads for a fresh install are posted with the release announcement (full ROM ZIP and the
OrangeFox package; OrangeFox also
[here](https://drive.google.com/file/d/1xBW7txkmoVJkYTCSU1t9ovKizOExB2vg/view?usp=sharing)). Check
them against these SHA-256 values, not only a copy next to the files:

```
fb95ceb21fff296f2e280f8a589692cb175c07f5d4e8d2ed9491d6fe5be4aaaa  HyOS990_y2slte_0.3.0_20261214.zip
1d9ad125acb894b3b4727477c509290b70e297f187f80839fcb3d84bf8c5e553  OrangeFox_y2slte_recovery.tar
14e1ebd33cbf1135068b79e9f491747d45f1d8ad6c2bfda031e6e4feb5306837  OrangeFox_y2slte_recovery.img
```

Phones already on HyOS990 update through the Updater (Settings → About phone → check for updates).
The older beta 0.2.2 files ([folder](https://gofile.io/d/dQycO1N9),
`f4774b32...0b792  HyOS990_y2slte_20261130.zip`) still install and update to 0.3.0 from there.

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
  the frame watermark, tap to focus, zoom (up to 16x since 0.3.0), exposure, video recording at
  720p, 1080p and 4K, at 30 and 60 fps, with sound.
- Cast (Miracast screen casting from HyperOS), with sound, since 0.3.0.
- Camera in third-party apps (WhatsApp and others).
- GPS.
- Banking apps.
- Mobile data on a physical SIM, hotspot and wired headphones.

## Does not work or is incomplete

- **Random shutdowns from heat** (known, fix in testing): after the phone sleeps, the CPU
  temperature sensors stop reading, so the system never slows the CPU down; under heavy use (games,
  long camera use, installing an update) the chip can reach its hardware limit and the phone turns
  off by itself. Fixed in the next update.
- **Dolby Atmos crash after a reboot** (known, fixed in the next update): with Dolby on, the audio
  service can crash in a loop after a reboot; videos (Instagram and others) do not play, Dolby looks
  off and the system stutters.
- **Xiaomi camera app** (since 0.2.9): still incomplete, see "Works" for what was tested. Not
  working yet: the 0.6x ultra-wide button, the beauty effect and Xiaomi's photo processing (night,
  HDR, portrait blur, multi-frame); switching lenses while zooming may shift the framing. 4K at
  60 fps drops some frames (the phone gets hot). Filters are not tested yet.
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
- Incremental updates: the Updater offers them (0.3.0 has one from 0.2.9), but this one is almost
  as large as the full update (about 6 GB); the next ones should be much smaller.

## Not checked yet

Please report how all camera lenses (wide, ultra-wide, telephoto) and video recording behave in
third-party camera apps.

## Before you install

- Unlocking the bootloader trips Knox for good and erases the phone.
- This is a beta: keep backups, and expect bugs.
