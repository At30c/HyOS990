# HyOS990 beta: what works and what does not

HyperOS 4 (Android 17) for the Samsung Galaxy S20+ LTE (SM-G985F, `y2slte`), on the LineageOS 24.0
vendor and kernel. Current version: **0.2.2**. Install guide: [docs/install.md](install.md).
Downloads: [beta 0.2.2 folder](https://gofile.io/d/dQycO1N9) (ROM ZIP, OrangeFox Odin package, `SHA256SUMS`).
Report bugs in the [Issues](https://github.com/At30c/HyOS990/issues).

SHA-256 of the beta 0.2.2 files (check them against this page, not only the copy in the folder):

```
f4774b32e92adb57e8ab9ae283c7ed7d533220a516590ec891d428e716e0b792  HyOS990_y2slte_20261130.zip
108b6c73c59bf712fab0b3c5cccc52249bad3d57c267b7396c1c3f4135be3a7f  OrangeFox_y2slte_recovery.tar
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
- Wi-Fi.
- Calls on the physical SIM; eSIM profiles managed from Settings (Xiaomi LPA); disabling the
  physical SIM.
- Audio: speaker, microphone, sound recorder, Bluetooth audio.
- Battery protection (charge limit at 80%) and reverse wireless charging (PowerShare).
- HyperOS app freezer (Greeze) and performance boost.
- Hardware video decoding (Exynos OMX).
- Root through KernelSU-Next (only for apps you allow in its Manager).
- Camera in third-party apps (WhatsApp and others).
- GPS.
- Banking apps.
- Mobile data on a physical SIM, hotspot and wired headphones.

## Does not work or is incomplete

- **Xiaomi camera app**: does not work, because its post-processing is Qualcomm-only. Use another
  camera app for now; this is being looked at.
- **NFC**: not working.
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
- **Double tap to wake** and the AOD touch features are being reworked for the LineageOS kernel.
- **Dolby/MiSound effects** are not mapped to the Samsung Dolby on this vendor yet.
- **MTP in the OrangeFox recovery**: copying files hangs at 0%. Use `adb sideload` or `adb push`
  (see the install guide).
- Incremental updates: the Updater supports them, but for now each update downloads the full
  system (about 6 GB).

## Not checked yet

Please report how all camera lenses (wide, ultra-wide, telephoto) and video recording behave in
third-party camera apps.

## Before you install

- Unlocking the bootloader trips Knox for good and erases the phone.
- This is a beta: keep backups, and expect bugs.
