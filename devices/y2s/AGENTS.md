# Galaxy S20+ 5G (y2s, SM-G986B): device guide and record

This file belongs to the `y2s` device. It says what the builder knows about the phone, what a
maintainer may change, what cannot be done, and keeps the record of the work on this device. Agents
use it as the device's memory: read it before working on `y2s`, and add an entry for every
delivery. The rules apply to everyone, the repository owner and their agents included.

## Rules

1. **Scope.** Device work stays in `devices/y2s/`: `device.conf`, the device module layer
   `devices/y2s/port/`, device kernel patches (`KERNEL_DEVICE_PATCHES`, `devices/y2s/kernel/`) and
   this file. The device `MAINTAINER` (`device.conf`) owns this directory.
2. **The base belongs to the repository owner.** Everything outside `devices/` is the base: the
   builder (`build.sh`, `scripts/`), the base and platform module layers (`port/`,
   `platforms/`), `patches/`, `modules/`, `configs/`, `tests/` and the shared `docs/`. Only the
   repository owner (At30c) changes it, recorded in the root `AGENTS.md`. Anyone else who needs a
   base change (a new device key, a module that should be shared, a new partition scheme)
   contacts the owner through a direct channel (see the root `AGENTS.md`) with the idea; the owner
   decides and makes it.
3. **Record every delivery here**, in the same delivery: date, request, what changed (files),
   why, the checks (on the host and on the device) and what is pending. Do not present planned
   or untested work as done. The general rules of the root `AGENTS.md` (English in files, pt-BR
   only in the chat, no Python, everything built in `out/`, credits to third parties) still apply.
4. `devices/y2slte` inherits this device (`INHERITS=y2s`): a change here also changes y2slte.
   Put what only one of them needs in that device's own directory.

## Hardware, as the builder sees it

| Item | Value | Where |
|---|---|---|
| Platform | Samsung Exynos 990 (`exynos990`) | `platforms/exynos990/platform.conf` |
| Model | SM-G986B (5G, Shannon modem, Samsung RIL `IRadio` 1.4) | `MODEL`, `PRODUCT_MODEL` |
| Vendor base | official LineageOS 24.0 `y2s` | `VENDOR_CODENAME` |
| Kernel | LineageOS universal9830 with `y2s.config`, own Image and DTBO | `KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE` |
| Partitions | dynamic (`super` 9437184000 bytes, group `group_basic`), HyOS990 virtual A/B | `PARTITION_SCHEME`, `AB`, `SUPER_*`, `PARTITIONS` |
| AVB | factory vbmeta of G986BXXSNHYB2, patched to flags 3 | `AVB_DIR`, `AVB_VBMETA` |
| Panel | 1440x3200, also 1080x2400; density 588 (about 392 dp) | `PANEL_*` |
| Touch | Samsung `sec_ts` Y79A (`/sys/class/sec/tsp`: double tap, AOD, FOD) | kernel patch `0025` |
| Fingerprint | Qualcomm ultrasonic QBT2000 under the display | `FOD_*` |
| Haptics | Cirrus CS40L25 (`cs40l2x` driver) | `HAPTICS` |
| NFC | Samsung S.LSI (`/dev/sec-nfc`) and a Gemalto eSE | `NFC_CHIP` |
| eSIM | modem slot 2 (dual SIM: tray 1, tray 2 or eSIM) | `ESIM_SLOT` |
| Spare partition | `prism`, used as the Xiaomi `/mnt/rescue` and for the ShitBootloader kernel slots | platform `RESCUE_PARTITION` |

The hardware keys (`NFC_CHIP`, `HAPTICS`, `FOD_SENSOR`, `ESIM_SLOT`, `AB`) turn the matching
platform modules on (`REQUIRES=` in `module.conf`). Another Exynos 990 phone without that hardware
sets the key to its own value or leaves it empty, and those modules stay off.

## What can be done for this device

- Change values in `device.conf`: panel, fingerprint position and touch area, hardware keys, and
  the partitions list, within what the builder supports (below).
- Add or replace modules in `devices/y2s/port/<partition>/<name>/`. A module with the same
  partition/name as a platform or base module replaces it for this device only.
- Add kernel patches in `devices/y2s/kernel/` with `KERNEL_DEVICE_PATCHES=devices/y2s/kernel`.
  They are applied after the platform series in a separate worktree of the kernel. The S20+ needs
  none today.

Device modules today, hand-tuned for this panel: `product/Samsung brightness compatibility`,
`product/Samsung dynamic island`, `product/Stock display calibration`.

## What cannot be done (or not yet)

- In the builder (base changes, owner only): `PARTITION_SCHEME=legacy` (fixed system and vendor
  partitions only, as on the Galaxy S10+) and `AB=none` (a single slot) are refused by
  `scripts/device.sh`. Partitions outside `scripts/port.conf` cannot be added from here.
- Limits found on this hardware with the HyperOS donor (details in `docs/beta-status.md` and the
  root `AGENTS.md`):
  - IMS (VoLTE, VoWiFi) only exists for Qualcomm in HyperOS.
  - The Xiaomi camera app depends on Xiaomi post-processing that only exists for Qualcomm.
  - Dolby Atmos in the donor uses Qualcomm GEF/PAL.
  - Android Auto is missing from the China base.
  - Play Integrity fails, so DRM is Widevine L3.
  - The Samsung RIL is `IRadio` 1.4. Disabling the physical SIM needs 1.5, so it is emulated with
    `setSimCardPower`.
  - The LineageOS vendor has no software Codec2. APE, QCELP, WMA, WMV, AC-4 and E-AC-3 are lost.

## State on this model

Since 20/12/2026 this phone gets the same ROM as y2slte (`SHARED_DEVICES` in `devices/y2slte/device.conf`,
docs/porting.md): `./build.sh y2slte` builds it and the installer flashes the y2s DTBO. No build was installed on an SM-G986B. Every device test so far was done on the S20+ LTE
(`devices/y2slte`), which uses this vendor base, these modules and the same partition layout, but
its own kernel. The 5G modem has never been tested; the `y2s` images are built the same way and
are expected to behave the same everywhere else. Beta builds are only published for y2slte
(`docs/beta-status.md`).

## Record

Until 03/12/2026 the S20+ was the only device, so its whole history is in the root `AGENTS.md`.
New entries for this device go below, newest last.

- 03/12/2026 — Device file created (owner request: each device keeps its own guide and record, the
  root `AGENTS.md` keeps only the base).
  - Partition keys added: `PARTITION_SCHEME=dynamic`, `AB=virtual` and `PARTITIONS`. The super
    layout and the AVB inputs (`SUPER_*`, `AVB_DIR`, `AVB_VBMETA`) moved here from the platform.
  - Hardware keys added: `NFC_CHIP=slsi`, `HAPTICS=cs40l25`, `ESIM_SLOT=2`. `FOD_SENSOR=qbt2000`
    now also turns the fingerprint modules on.
  - Checks: the y2s and y2slte module plans are the same as before (74 modules). The image build is
    recorded in the root `AGENTS.md` entry of the same day.
- 20/12/2026 — OrangeFox recovery for the SM-G986B built in GitHub Actions (OrangeFox_y2s run
  50569395385, not published): hashes checked; its kernel, DTB and DTBO equal the y2s prebuilts.
  - Odin package `OrangeFox_y2s_recovery.tar` (SHA-256 `3e4d8792…b2c0`, next to the image in
    `out/release/orangefox/ci/run-50569395385/OrangeFox_y2s/`): `vbmeta.img` and `cache.img` are the ones of
    the y2slte package (owner's indication). The vbmeta equals the one in the one-ROM ZIP; the cache
    only holds `/recovery/command`.
  - `docs/install.md`: same steps for both models, with a table of the recovery files.
  - Pending: any test on an SM-G986B, including its CACHE size (the image is for 600 MiB, the size on
    the y2slte).
- 21/12/2026 — `port/product/Touch low power during AOD` applies here too: the same libperfmgr powerhint reopens the touchscreen
  when the AOD puts the display in DOZE, so double tap to wake should now work over the AOD. Not tested on the S20+ yet.
