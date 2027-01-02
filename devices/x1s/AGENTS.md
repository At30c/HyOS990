# Galaxy S20 5G (x1s, SM-G981B): device guide and record

This file belongs to the `x1s` device. It says what the builder knows about the phone, what a
maintainer may change, what cannot be done, and keeps the record of the work on this device. Agents
use it as the device's memory: read it before working on `x1s`, and add an entry for every
delivery. The rules apply to everyone, the repository owner and their agents included.

## Rules

1. **Scope.** Device work stays in `devices/x1s/`: `device.conf`, the device module layer
   `devices/x1s/port/` (none yet), device kernel patches (`KERNEL_DEVICE_PATCHES`, none) and this file.
   The device `MAINTAINER` (`device.conf`) owns this directory.
2. **The base belongs to the repository owner.** Everything outside `devices/` is the base (the
   builder, `port/`, `platforms/`, `patches/`, `modules/`, `configs/`, `tests/`, shared `docs/`).
   Only the repository owner (At30c) changes it, recorded in the root `AGENTS.md`.
3. **Record every delivery here**, in the same delivery: date, request, files, why, checks and what
   is pending. Do not present planned or untested work as done. The general rules of the root
   `AGENTS.md` still apply.
4. **`INHERITS=y2s`.** The S20+ `device.conf` and its module layer (`devices/y2s/port/`) apply first;
   a change there also reaches the x1s. Put what only the Galaxy S20 needs here.

## Hardware, as the builder sees it

| Item | Value | Where |
|---|---|---|
| Platform | Samsung Exynos 990 (`exynos990`) | `platforms/exynos990/platform.conf` |
| Model | SM-G981B (5G); the LTE SM-G980F (`x1slte`) is not in the builder | `MODEL`, `PRODUCT_MODEL` |
| Vendor base | official LineageOS 24.0 `x1s`, nightly of 18/12/2026 | `VENDOR_CATALOG`, `VENDOR_CODENAME` |
| Kernel | LineageOS universal9830 with `x1s.config` (the S20+ without its ToF camera, `CONFIG_MODEL_X1S`): own Image and DTBO (overlays `eur_open_05`, `16`, `17`, `19`, `21`) | `KERNEL_DEVICE_FRAGMENT`, `KERNEL_DTBO_TABLE` |
| Partitions | dynamic, same `super` as the S20+ (9437184000 bytes), HyOS990 virtual A/B | inherited |
| AVB | the LineageOS x1s `vbmeta.img` (flags 3), not a factory one | `AVB_VBMETA` |
| Panel | 6.2" 1440x3200 (Samsung `s6e3hab` "hubble1"), also 1080x2400 and 720x1600; density 588 | inherited |
| Display calibration | the S20+ modules: the Galaxy S20 factory overlay has the same values (see `device.conf`) | `devices/y2s/port/` |
| Fingerprint | Qualcomm ultrasonic QBT2000, position estimated (`device.conf`) | `FOD_*` |
| NFC, haptics, GNSS, wireless charging, eSIM | as the S20+ (S.LSI, CS40L25, BCM4775, Qi/PowerShare, slot 2), not checked on an x1s | inherited |
| Face unlock | off (the S20+ face engine was not tested here) | `FACE_UNLOCK=` |
| Recovery | OrangeFox_y2s variant `x1s` (the y2s recovery carries the S20+ DTBO, whose touch failed on the Ultra), untested | At30c/OrangeFox_y2s |

## Not known yet

- Whether the MIVI camera adapter (`vendor/Xiaomi MIVI camera`) fits: the S20 has the S20+ cameras without the ToF
  (12 MP wide, 12 MP ultra-wide, 64 MP telephoto; LineageOS x1s gives the telephoto the S20+ camera ID 52), but the
  adapter was only run on the S20+.
- The fingerprint icon and sensor position: estimated from millimeters (`device.conf`).
- Everything else: no tester has run a build yet.

## Record

- 02/01/2027 — **Device added** (owner's request: initial support for the x1s, informed by the Android-Dumps dump).
  The z3s choices apply: the LineageOS x1s nightly of the week of the y2s and z3s vendors (18/12/2026; x1s builds
  are weekly) and no Samsung firmware download (vbmeta from LineageOS, display values and fingerprint distance from
  the Android-Dumps dump, which is of the LTE SM-G980F, G980FXXSDEVB1, Android 12: the only Galaxy S20 dump there).
  - `device.conf` with `INHERITS=y2s` and only what differs: vendor, kernel fragment and DTBO table, model, vbmeta,
    fingerprint position (estimated), no face unlock.
  - Base pieces (root `AGENTS.md`): `HYOS_LINEAGE_VENDOR_X1S_*` in `scripts/dependencies.sh` (SHA-256 as
    download.lineageos.org publishes it), `configs/kernel/lineage/x1s.cfg` (LineageOS universal9830-common
    `f8db0251`), `configs/avb/vbmeta-SM-G981B.img` (LineageOS x1s 18/12/2026 `vbmeta.img`, `c9873fdb…`).
  - Dump findings (`out/analysis/x1s-dump`): the factory overlay `framework-res__auto_generated_rro_vendor.apk`,
    decoded with apktool, has arrays, bools, dimens, strings and public equal to `configs/samsung-stock/values`;
    integers differ only in `config_AFPC_model` (200101). The DTBO `qbt2000` node: `qcom,position =
    "32.34,0.00,9.00,4.00,14.80,14.80,13.00,13.00,5.00"` (`qcom,modelinfo = "G98X"`). Panel `s6e3hab_hubble1`, modes
    1440x3200 48/60 Hz, 1080x2400 and 720x1600 up to 120 Hz.
  - LineageOS findings: the x1s kernel fragment differs from the y2s one only by the ToF camera and
    `CONFIG_MODEL_X1S`; the x1s device tree has the same `display_id_4633128672291735937.xml` and telephoto ID 52 as
    y2s and z3s; `super_empty.img` 9437184000 bytes, group `samsung_dynamic_partitions` 9432989696; `vbmeta.img`
    flags 3, the LineageOS key of the z3s one, property descriptors only (`avbroot avb info`).
  - Checks: `./build.sh --list-devices` lists it; `hyos_load_device x1s` gives the inherited and own keys;
    `port.sh plan --device x1s` lists 105 modules (the S20+ calibration, HWC and MIVI modules, no face unlock).
  - Pending: the kernel build, the vendor extraction (and the HWC library check), the first ROM build, the OrangeFox
    `x1s` variant, a tester.
- 02/01/2027 — **Kernel built** (`scripts/lineage_kernel.sh x1s`, local, 12:22 to 12:52, log
  `out/logs/local-x1s/kernel-x1s-first.log`, no errors): `out/kernel/out-lineage/x1s` Image `ec35c5b4…` (43,575,312
  bytes), dtb.img `95968752…` (the Exynos 990 dtb, the same as the z3s one), dtbo.img `7009d1de…` (the 5 overlays of
  `x1s.cfg`). LineageOS commit `1a781d0`, platform series `1db37acc…` (the one of the S20+ and z3s kernels).
- 02/01/2027 — **Vendor extracted** (`scripts/lineage_vendor.sh x1s`, log `out/logs/local-x1s/extract-x1s.log`):
  `out/extract/lineage/x1s/lineage-24.0-20261218-nightly-x1s-signed` (vendor 446 MB). Its `libexynosdisplay.so` is the
  y2s one (`ae60ade3…`, 879,912 bytes), so `vendor/HWC config groups per resolution` patches it as on the S20+, with
  no change. `./build.sh x1s extract` first stopped at the HyperOS step, because the nezha package had been deleted in
  the `out/` cleanup; the extractor now reuses a complete extraction without its package (base, root `AGENTS.md`),
  and the stage then reuses both extractions.
  - Pending: the first ROM build, the OrangeFox `x1s` variant, a tester.
- 02/01/2027 — **OrangeFox x1s** (owner's request): OrangeFox_y2s got the `x1s` variant (commit `c4af595`: the x1s
  kernel of this device imported as `prebuilt/x1s`, the workflow, `import_kernel.sh` and `repack_ramdisk.sh` accept
  `x1s`). Actions run 53323790879 built `OrangeFox_x1s_recovery.img` `b67cda46…` (AVB verifies; its header has the x1s
  Image and DTBO) and the Odin tar `OrangeFox_x1s_recovery.tar` `ed248ac5…` (recovery, the LineageOS x1s vbmeta, the
  usual cache.img with the recovery command). Both in the owner's Drive test folder `HyOS/Testes` with their
  `SHA256SUMS`. Untested: first the recovery hardware basics (touch, display, adb, MTP, vibration, battery, mounts,
  fastbootd) on a Galaxy S20 5G, then the ROM.
