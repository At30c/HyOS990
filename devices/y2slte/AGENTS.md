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
- installing 0.2.7 (0.2.6 was never installed), and checking the state left by the interrupted `update_engine` command;
- validating double tap to wake (kernel patch `0025`) and NFC;
- the ShitBootloader slot rollback test with an A/B OTA;
- the eSIM losing the network, and mobile data on it;
- the lags the owner started seeing on 03/12/2026 (phone on a build before 0.2.6; check `ro.hyos.version`): to be investigated on
  the device; no cause known yet. They show mostly when switching between apps and when opening the
  control center (both are blur-heavy HyperOS animations: launcher/recents and SystemUI). Main
  suspect: the kernel started through the ShitBootloader kexec (0.2.5, patches `0017`/`0018`) not
  restoring DVFS/power state as a direct S-Boot boot does; compare both boots on the same gesture.
- a second fingerprint cannot be enrolled since the 0.2.5 update (03/12/2026 report). The first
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
