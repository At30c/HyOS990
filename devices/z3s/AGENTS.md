# Galaxy S20 Ultra 5G (z3s, SM-G988B): device guide and record

This file belongs to the `z3s` device. It says what the builder knows about the phone, what a
maintainer may change, what cannot be done, and keeps the record of the work on this device. Agents
use it as the device's memory: read it before working on `z3s`, and add an entry for every
delivery. The rules apply to everyone, the repository owner and their agents included.

## Rules

1. **Scope.** Device work stays in `devices/z3s/`: `device.conf`, the device module layer
   `devices/z3s/port/` (none yet), device kernel patches (`KERNEL_DEVICE_PATCHES`, none) and this file.
   The device `MAINTAINER` (`device.conf`) owns this directory.
2. **The base belongs to the repository owner.** Everything outside `devices/` is the base (the
   builder, `port/`, `platforms/`, `patches/`, `modules/`, `configs/`, `tests/`, shared `docs/`).
   Only the repository owner (At30c) changes it, recorded in the root `AGENTS.md`.
3. **Record every delivery here**, in the same delivery: date, request, files, why, checks and what
   is pending. Do not present planned or untested work as done. The general rules of the root
   `AGENTS.md` still apply.
4. **`INHERITS=y2s`.** The S20+ `device.conf` and its module layer (`devices/y2s/port/`) apply first;
   a change there also reaches the z3s. Put what only the S20 Ultra needs here.

## Hardware, as the builder sees it

| Item | Value | Where |
|---|---|---|
| Platform | Samsung Exynos 990 (`exynos990`) | `platforms/exynos990/platform.conf` |
| Model | SM-G988B (5G) | `MODEL`, `PRODUCT_MODEL` |
| Vendor base | official LineageOS 24.0 `z3s`, nightly of 20/12/2026 | `VENDOR_CATALOG`, `VENDOR_CODENAME` |
| Kernel | LineageOS universal9830 with `z3s.config` (Ultra cameras GH1/2L3/HM1/IMX586, S2MIW04 wireless charger, A96T3X6 SAR): own Image and DTBO | `KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE` |
| Partitions | dynamic, same `super` as the S20+ (9437184000 bytes), HyOS990 virtual A/B | inherited |
| AVB | the LineageOS z3s `vbmeta.img` (flags 3), not a factory one | `AVB_VBMETA` |
| Panel | 6.9" 1440x3200, also 1080x2400; density 588 | inherited |
| Display calibration | the S20+ modules: the factory overlay of the SM-G988B has the same values (see `device.conf`) | `devices/y2s/port/` |
| Fingerprint | Qualcomm ultrasonic QBT2000, position estimated (`device.conf`) | `FOD_*` |
| NFC, haptics, GNSS, wireless charging, eSIM | as the S20+ (S.LSI, CS40L25, BCM4775, Qi/PowerShare, slot 2), not checked on a z3s | inherited |
| Face unlock | off (the S20+ face engine was not tested here) | `FACE_UNLOCK=` |
| Recovery | OrangeFox_y2s variant `z3s` (the y2s recovery has no touch on the Ultra: its DTBO describes the S20+ touch) | At30c/OrangeFox_y2s |

## Not known yet

- Whether the MIVI camera adapter (`vendor/Xiaomi MIVI camera`) maps the Ultra lenses (108 MP wide, ultra-wide,
  48 MP periscope, 3D ToF) right: it was written for the S20+ camera IDs.
- The fingerprint icon and sensor position: estimated from millimeters (`device.conf`).
- Everything else: no tester has run a build yet.

## Record

- 01/01/2027 — **Device added** (owner's request: bring the S20 Ultra, after a user report that the y2s OrangeFox has
  no touch on it; the user could not send logs). Owner's choices: the LineageOS z3s nightly of 20/12/2026 (the week
  of the y2s vendor) and no Samsung firmware download (vbmeta from LineageOS, display values from the Android-Dumps
  factory dump).
  - `device.conf` with `INHERITS=y2s` and only what differs: vendor, kernel fragment and DTBO table, model, vbmeta,
    fingerprint position (estimated), no face unlock.
  - Base pieces (root `AGENTS.md`): `HYOS_LINEAGE_VENDOR_Z3S_*` in `scripts/dependencies.sh`,
    `configs/kernel/lineage/z3s.cfg` (LineageOS universal9830-common `f8db0251`), `configs/avb/vbmeta-SM-G988B.img`
    (LineageOS z3s 20/12/2026 `vbmeta.img`, `bb5395b3…`).
  - Checks: `./build.sh --list-devices` lists it; `hyos_load_device z3s` gives the inherited and own keys;
    `port.sh plan --device z3s` lists the S20+ calibration modules and no face unlock. The SM-G988B factory overlay
    (`b33bc39e…`) decoded: arrays, bools, dimens and strings equal to `configs/samsung-stock/values`, only
    `config_AFPC_model` differs.
- 01/01/2027 — **Kernel built** (`scripts/lineage_kernel.sh z3s`, local, log `out/logs/local-z3s/kernel-z3s-first.log`,
  no errors): `out/kernel/out-lineage/z3s` Image `e9578870…` (43,780,112 bytes), dtb.img `95968752…`, dtbo.img
  `1597b63e…` (the 7 overlays of `z3s.cfg`). LineageOS commit `1a781d0`, platform series `1db37acc…`, the same
  sources as the S20+ kernel plus the z3s fragment. Imported into OrangeFox_y2s (`prebuilt/z3s`, commit `89e55ef`);
  its Actions build (run 53221280737) and the vendor extraction (`./build.sh z3s extract`) followed.
- 01/01/2027 — **First ROM build** (local, `./build.sh z3s --from kernel --to package --format zip`, log
  `out/logs/local-z3s/build-0.4.6.log`, done at 22:31; recovery ZIP only, no OTA yet). Two stops, both fixed in the
  base: `vendor/HWC config groups per resolution` only knew the y2s `libexynosdisplay.so` (the z3s one, `bc10f6e1…`,
  has the same `getDisplayAttribute` at the same offset, checked with llvm-objdump; the module now has both), and
  `scripts/micam_stack.sh` only took `y2s|y2slte`. Outputs (`out/package/z3s-lineage`): `HyOS990_z3s_20270101.zip`
  `791a3e34…` (6,277,400,088 bytes; installer for `G988B` only, 0.4.6, the ShitBootloader loader in boot, the z3s
  kernel slot `boot_slot.img` `12765965…`, the z3s DTBO, the LineageOS z3s vbmeta) and `HyOS990_kernel_z3s_20270101.zip`
  `e8dfa045…` (kernel only, PC). The ROM ZIP and the OrangeFox z3s (`OrangeFox_z3s_recovery.img`/`.tar`) are in the
  owner's Drive test folder `HyOS/Testes` with their `SHA256SUMS`, not in the public root. Nothing tested on an S20
  Ultra: first the recovery hardware basics (touch, display, adb, MTP, vibration, battery, mounts, fastbootd), then
  the ROM.
- 01/01/2027 — XDA text updated: the S20 Ultra is "in testing", test builds in the `Testes` folder, testers asked to
  talk to the owner first.
