# HyOS990 changelog

HyperOS 4 (Android 17) for the Samsung Galaxy S20+ LTE (SM-G985F, `y2slte`) and 5G (SM-G986B, `y2s`, untested). Newest first. Each
version is installed through the system Updater (Settings → About phone → check for updates) or, for
a fresh install, from its full ZIP ([install guide](install.md)). What works today:
[beta status](beta-status.md). Bugs: [Issues](https://github.com/At30c/HyOS990/issues).

## 0.4.6 (31/12/2026)

Follows 0.4.3: 0.4.4 and 0.4.5 were test builds and the Updater never offered them. For a fresh install, the full ZIP
is `HyOS990_S20Plus_20261231.zip` (6.3 GB, from the recovery). The Updater offers it since 01/01/2027: 156 MB from 0.4.3,
the full 5.9 GB package from older versions.

- Face unlock: enroll your face, with a live preview in the HyperOS ring, and unlock with it. It runs on our own face
  driver (HAL) with the Samsung face engine. Like any camera-based face unlock, it is less secure than the fingerprint.
- eSIM: calls and mobile data work, and the switch in Settings turns the eSIM off and on.
- GPS: a quicker first fix, about 6 seconds on average over a day of use. The chip now gets the Broadcom orbit data
  and the cell of the SIM in use.
- Smoothness: memory settings tuned for the 8 GB of the S20+ (when apps are closed, swap, and the free memory the
  kernel keeps). TikTok and other video apps, and going back to the home screen, stutter much less.
- Display: 60 Hz can be chosen at 1080p (it stayed at 120 Hz). The "Adaptive refresh rate Pro" switch, which did
  nothing on this panel, is hidden.
- Touch: the HyperOS setting that ignores accidental touches on the screen edges is available and works.
- Vibration: the HyperOS haptic effects play on the S20+ vibrator.
- Boot: the HyperOS logo at power on, in place of the Samsung one (written by the recovery ZIP and by updates).
- Network: Wi-Fi and mobile data are checked against Google's servers instead of the Chinese ones, so the connection
  check is faster.
- Battery: the Mi NFC cards app (China transit and bank cards) is removed, and the secure element service starts
  again. Its jobs had kept the phone awake for almost two hours in a day.
- Camera: fixed the phone restarting by itself a few seconds after the rear camera opened (0.4.2 and 0.4.3).
- Keyboards: the Baidu and iFlytek keyboards (and Xiaomi Type) left after the update to 0.4.3 are removed.
- Bluetooth: aptX HD is offered to headphones that support it (not tested with aptX headphones yet).
- Logs: the face engine no longer floods the system log during a face scan.

## 0.4.3 (24/12/2026)

First release of the 0.4 line (0.4.0 to 0.4.2 were test builds and were not published). From 0.3.3 the Updater offers
it as a 674 MB download; for a fresh install, the full ZIP is `HyOS990_S20Plus_20261224.zip` (6.3 GB, from the
recovery).

- HyperOS updated to OS4.0.7.0 (Xiaomi 17 Ultra China, 04/11/2026), on the 19/12/2026 LineageOS vendor nightly.
- Video: recording and playback use the Exynos hardware codecs again; 4K at 60 fps records at 59.5 fps, and the video
  mode no longer stays blurred.
- Xiaomi camera app:
  - sharper photos: the frames of a photo are aligned on the Exynos warp hardware before they are merged;
  - night photos on the main camera, automatic HDR ("HDR A") on bright scenes, and zoomed photos no longer close the
    camera;
  - the photo thumbnail shows the right colors, and the camera no longer keeps memory after photos (the phone got slow
    and warm);
  - JPEG, preview copies and the front camera mirror run on the Exynos hardware.
- Keyboard: Gboard is the system keyboard, in place of the Chinese Xiaomi keyboards (Sogou, Baidu, iFlytek, Xiaomi Type).
  After an update, Baidu and iFlytek (and Xiaomi Type, if the Xiaomi store had updated it) stay installed: pick Gboard
  in the keyboard settings or uninstall them (0.4.4 removes them).
- Keyboard bar (keyboard switch and clipboard under Gboard): no black band when Gboard opens, and the clipboard shows
  what was copied.
- MiSound: our own effect (equalizer, SoundID and virtual surround on Bluetooth headphones).
- Double tap wakes the phone over the always-on display again.
- Updater: an incremental update is still offered after an update installed through the Updater.

## 0.3.3 (20/12/2026)

- One ROM for the Galaxy S20+ LTE and the S20+ 5G: the installer flashes the overlay of the phone and the system takes the
  right model name at boot. The 5G has never been tested.
- A full ZIP that installs from the recovery again: the 0.3.0 one stopped with "parse errors".
- No visible change on the S20+ LTE coming from 0.3.2.

## 0.3.2 (19/12/2026)

- Smoothness: the screen compositor (SurfaceFlinger) was limited to the slow CPU cores by a setting made
  for the donor phone; it now uses the fast cores, with clearly fewer stutters (tested live).
- Memory: the HyperOS memory service, which kept retrying a reclaim this kernel cannot do, is off;
  swap uses the faster lz4 compression.
- App launch: the system threads that start an app no longer wait on the slow CPU cores.
- Animations: the HyperOS boost for the app that draws an animation (control center, recents, opening and
  closing apps) now works on this kernel; control center frames are about 20% to 35% faster in our test.
- Apps: the screen compositor no longer waits for a free CPU core, and the automatic brightness no longer
  wakes a system service at every step; far fewer stutters in the Spotify player in our test.
- Update size: the Updater offers 0.3.2 from 0.3.1 as a 24 MB download (227 MB for the previous one).

## 0.3.1 (18/12/2026)

- Smaller updates: the update from 0.3.0 is 227 MB (0.3.0 itself was almost 6 GB).
- Overheating: the CPU temperature sensors stopped reading after the phone slept, so the system
  never slowed the CPU down and the phone could shut down by itself from heat ("random reboots").
  Fixed (the boot loader no longer touches the temperature sensors before starting the system) and
  checked on the device.
- Dolby Atmos: the audio service could crash in a loop after a reboot with Dolby on (videos did not
  play, Dolby looked off, the system stuttered). Fixed and checked on the device.
- Smoothness: the CPU/GPU boost now lasts a little after the finger lifts and the GPU gets a higher
  floor during animations (control center, closing apps).

## 0.3.0 (15/12/2026)

- Xiaomi camera app: zoom past 8x on the rear camera (tested up to 16x); switching lenses may still
  shift the framing.
- Xiaomi camera app: fixed the rear camera not opening, and the phone slowing down after the camera
  was used (the camera service kept up to 2 GB of memory).
- Cast (Miracast): HyperOS screen casting works, with sound
  ([issue #1](https://github.com/At30c/HyOS990/issues/1)).
- Boot: the ShitBootloader loader is rebuilt from source (no visible change).
- Xiaomi camera app, not working yet: the 0.6x ultra-wide button, portrait blur, the beauty effect
  and Xiaomi's photo processing.

## 0.2.9 (06/12/2026)

- Xiaomi camera app: works on the Samsung cameras (first version). Tested: live preview, photos
  with the frame watermark, tap to focus, zoom up to 8x, exposure, video at 720p, 1080p and 4K, at
  30 and 60 fps, with sound.
- Not working yet at that point: zoom past 8x, the 0.6x ultra-wide button, the beauty effect and
  Xiaomi's photo processing (night, HDR, portrait); 4K at 60 fps drops some frames.

## 0.2.8 (04/12/2026)

- Dolby Atmos stays on (or off) after a reboot, as you left it.
- Fingerprint: enrolling another fingerprint no longer fails at once with "could not, try again"; the
  reader recalibrates for the current temperature before an enrollment.
- Wi-Fi: networks that offer WPA3, including WPA2/WPA3 mixed ones such as phone hotspots, connect.

## 0.2.7 (03/12/2026)

- Fingerprint: new HyOS990 fingerprint HAL; enrolling works again and the HyperOS touch animation on
  the sensor plays.
- Vibration: new HyOS990 vibrator HAL using the whole Cirrus waveform table, with HyperOS haptic
  effects calibrated on the device.
- Double tap to wake no longer stops working at random.
- NFC: the HyperOS NFC service is included and set up for the Samsung NFC chip.
- eSIM: 2G stays off on both SIMs.
- Battery: two system services that restarted every 5 seconds are fixed or removed, and a display log
  message repeated on every frame is gone.
- Kernel: AF_VSOCK support; the ShitBootloader loader is installed in the boot partition by the system
  after a confirmed boot.

## 0.2.5 and 0.2.6

Test builds, not published as updates.

## 0.2.4 (01/12/2026)

- Updater: fixes the 0.2.3 update failing at "Optimizing system".
- Includes the 0.2.3 changes below.

## 0.2.3 (01/12/2026)

- eSIM: 2G is removed from both SIM slots at every boot, so the eSIM no longer gets stuck without
  service on 2G.
- System logs: SELinux fixes for the first-boot formatting of the rescue partition (prism).
- Kernel: each update stores its kernel image on prism, for the ShitBootloader A/B kernels.

## 0.2.2 (30/11/2026), first public beta

- Sound recorder records again (Xiaomi preinstalled apps get their system permissions back).
- Video feeds (Pinterest and others) no longer freeze when a video scrolls away.
- A physical SIM disabled by the user stays disabled after a reboot.
- 38 SELinux access fixes between HyperOS and the LineageOS vendor.
- The Xiaomi rescue log directory lives on the unused Samsung prism partition.

## 0.2.1 (29/11/2026)

- eSIM: the "Enable eSIM" switch works on the Samsung modem; the eSIM is no longer listed as a
  physical SIM.
- Notifications: the voicemail notification is no longer re-posted every few minutes.
- Recovery installs refuse a recovery that would double the A/B partition suffix (E1002).
