# Kernel: CIP 4.19.325, KernelSU-Next and current LLVM

Work of 14 and 15/11/2026 on the S20+ kernel tree (`out/kernel/merge-tree`, branch
`cip-merge` of the repository `out/kernel/src/exynos990`; default tree of
`scripts/kernel.sh` and of the `kernel` stage since 15/11). **The full build passes**
(15/11/2026: `Image`, device trees, `boot.img`, `dtbo.img` and `dtbo_lte.img`). Since
22/11/2026, with Android Clang 14 r450784d and the `patches/kernel/hyos990-cip/` series, **the CIP
kernel boots HyperOS** on the y2slte; see the section "Test boots on HyperOS" at the end. The
default of the `kernel` stage went back to ExtremeKRNL and remains so until the user decides.

## Commit timeline (on top of `master`)

| Commit | Content |
|---|---|
| `9d810b275` | `can_umount()`/`path_umount()` from Linux 5.9 (used by KernelSU) |
| `9eeba9114` | Manual hooks of legacy KernelSU-Next (exec, faccessat, read, stat, reboot, input, avc) |
| `fcc7b1305` | Normalized permissions: Samsung's tarball marked all 73 thousand files as executable |
| `b0968b060` | Tree of `v4.19.325-cip137` (synthetic commit on top of `v4.19.87`) |
| `8b344d32f` | CIP merge (291 conflicts resolved) |
| `697882055` | Legacy KernelSU-Next `e5f5ec998de8` imported into `drivers/kernelsu/` |
| `2d2b8f098` | Adaptations that the KernelSU Kbuild would make through `sed` during the build |
| `0e74c1a90` | Build with clang 21 (`LLVM=1`, integrated assembler) and EMS without `RT_GROUP_SCHED` |
| `dd8347c04` | Merge fixes found during the build (first part) |
| `10b902587`, `4ffb6705f`, `909250648` | Modern EROFS and LZ4 from StockMod (EROFS section) |
| `8868844fc` | Samsung `firmware/` blobs, which `.gitignore` left out of git |
| `b929634c9` | Completion of the merge and clang 21 fixes: the kernel compiles and links |

Patches `0001`–`0013` of `patches/kernel/hyos990/` cover the commits on top of the
Samsung base up to the KernelSU hooks. The series after the merge is in
`patches/kernel/hyos990-cip/` (`0001`–`0008`, `git am` on top of the merge commit
`8b344d32f`). Not exported as files: the permission normalization
(`fcc7b1305`, 9 MB), the merge itself (`8b344d32f`, 26 MB) and the firmware blobs
(`8868844fc`, from Samsung's package); they are in the remote kernel repository.

**Remote repository (15/11/2026):** `At30c/HyOS990-kernel` (private), branches `cip-merge`
(default) and `master`. For the push, the commit `Linux 4.19.87` (previously shallow, without parents)
became a parentless root, which rewrote the hashes of `cip-merge` above it with identical
trees (local backup: branch `cip-merge-raso`; hash map in `AGENTS.md`).

## CIP merge

- Source: tag `v4.19.325-cip137` (`1bb512106982`) from
  `git.kernel.org/pub/scm/linux/kernel/git/cip/linux-cip.git`, branch `linux-4.19.y-cip`,
  fetched with `--depth 1`. Samsung's tree (4.19.87) has no history in common
  with Linux; the three-way merge used `v4.19.87` as the ancestor.
- 754 files changed by both sides; 291 conflicts. Resolution:
  - 61 hunks where one side already contained the other's change (backports from the
    Android common kernel that CIP also has);
  - 132 hunks with adjacent changes, through fine line-by-line merging. That
    step went wrong in two files (duplicated body in `hid-core.c` and broken block
    in `f2fs_evict_inode`), which were fixed; a scan for duplicated blocks found no
    other cases;
  - the rest by hand, preserving Samsung's code and the CIP fixes.
- **Kept whole from Samsung** (rewritten by Samsung; CIP fixes to be ported
  later): `f_ncm.c`, `spi-s3c64xx.c`, `serial/samsung.c`, `leds-ktd2692.c`,
  `rtc-s3c.c`, `phy-exynos5-usbdrd.c`, `exynos-pmu.c`, `exynos-iommu.c`, `pl330.c`,
  `ufshcd.c`, `r8152.c` and `loop.c` (the latter has the Android backports for APEX,
  such as `LOOP_CONFIGURE`).
- **Whole from CIP:** `drivers/char/random.c` (Linux 5.18 generator), with the
  ChaCha constants in `include/crypto/chacha.h`.
- **Numbering collisions:** `MMC_TIMING_SD_EXP(_1_2V)` became 12/13 and
  `MMC_CAP_NEED_RSP_BUSY` bit 21 (11 and 22 are Samsung's); `SW_MACHINE_COVER`
  (0x10) among Samsung's key codes.
- **Samsung MPTCP disabled:** CIP restructured the TCP functions it hooks into,
  and HyperOS does not use Download Booster.

## Compiler

User decisions: first AOSP clang `r383902`; then, on finding out that Samsung's
package ships its own toolchain (`toolchain/`: clang 8 `r349610-jopp` and
GNU binutils 2.25), Samsung's toolchain; finally, **apply CIP and use the most recent
clang**. The build uses the system clang (21.1.8) with `LLVM=1 LLVM_IAS=1`. The
ShitStock kernel (`At30c/SSM_990v2BYEXTREME`) uses AOSP clang 14
(`r450784d`) on top of CIP 4.19.325-cip119.

Adjustments for current LLVM: vDSO linked with `-fuse-ld=lld`; new clang
15+ warnings demoted from error to warning; `SEC_DEBUG_BAD_STACK_CAREFULLY` disabled
(undefined symbol in `entry.S`, which the integrated assembler rejects).

## Android 17

The backports from `docs/kernel-backports.md` remain in the tree after the merge
(calls 424, 434 and 436, capabilities 38–40, `cgroup.kill`, `hypsys`, `gpu_mem`).
Samsung's Fluid RT was adapted to compile without `RT_GROUP_SCHED`, which Android
requires disabled.

## Build errors resolved (15/11/2026)

There were 99 occurrences in about 25 files; resolved in `b929634c9` (details in the
commit message). Criterion: preserve Samsung's behavior where the file is
Samsung's and the CIP fixes where they do not conflict.

- **Automatic merge without a marked conflict** (the most dangerous error, because git gives
  no warning):
  - `hci_sock.c`: Samsung disables HCI `ioctl` and `bind` by commenting out the whole
    body; new CIP `/* */` comments closed the block; they became `//`.
  - `irq-gic.c`: CIP header of `gic_set_affinity` with Samsung's body; Samsung's
    one prevails.
  - `mmc/core/block.c`: CIP's `card_busy_detect` (without `request`, used in `ioctl`)
    became `card_busy_detect_ioctl`; read and write use Samsung's.
  - `ufs.h`/`ufshci.h` reverted to Samsung's (`ufshcd.c` is entirely Samsung's).
  - `dw_mmc-exynos.c`, `exynos_adc.c`, `dwc3/gadget.c`: CIP hunks that landed in
    Samsung functions; removed.
  - Duplicated `case` labels (`xhci-ring.c`, `f_fs.c`, `dwc3`), `usb/core/message.c`,
    `hub.c`, `dm-verity-debug.c` (`atomic_t`), `tcp_ipv4/6.c` (MPTCP leftovers),
    `ion_buffer_protect.c` (new `genpool_algo_t`), `FT_MAX` in `fs_types.h`.
- **Clang 21:** `DMA_BIT_MASK` in the Linux 6.x form; `implicit-int` fixed;
  `sscanf` with a 1-byte overflow (`light_colorid.c`) fixed; `enum-compare` and
  `format-truncation` demoted to warnings in the `Makefile`.
- **Linking:** the FMP FIPS script looked for `aarch64-linux-gnu-readelf`; it now
  uses Kbuild's `READELF` (`llvm-readelf`).
- **Firmware:** 32 `firmware/` blobs existed only as ignored files in the original
  tree; registered with `git add -f`.

Verification: full `./build.sh kernel` (log without errors; only Kconfig and
device tree warnings, also present in Samsung's tree). Version
`4.19.325-cip137-st21-gb929634c915c` (`hyos990@hyos990`), KernelSU-Next built in (`kernelsu.*`
parameters in the `Image`). The `boot.img` header matches the factory one
(`bootimg.sh boot-info`), only the kernel size changes. The five suites passed.
**Not tested on the device.**

## DTBO of y2s and y2slte (14/11/2026)

As in the StockMod kernel (ExtremeKRNL in the `ShitStockModOrSomething` fork), a single
`Image` serves both devices and only the DTBO changes. With `--device y2s` (default),
`scripts/kernel.sh` generates `dtbo.img` (y2s) and, rebuilding only the device trees with
`HYOS_DEVICE=y2slte`, `dtbo_lte.img` (y2slte); `--no-lte-dtbo` turns this off. The choice is
made at install time, by the model in the bootloader (`G985F` = LTE, `G986B` = 5G; any other device aborts), in
`scripts/installer/kernel-dtbo.edify`, for the `package` stage (not yet implemented).

Verified (device trees only, without the kernel): both generated tables are byte-for-byte
identical to the factory ones in the table bytes: `dtbo.img` with that of `G986BXXSNHYB1`
(8 entries, revisions 4–255) and `dtbo_lte.img` with that of `G985FXXSNHXL1` (2 entries,
revisions 0–20 and 21–255). The defconfigs of the two models differ only in `CONFIG_NETPM`
(enabled on the 5F); the single `Image` uses the y2s one, like StockMod.

## EROFS (14/11/2026)

The HyperOS partitions are EROFS with LZ4 (mandatory feature `lz4_0padding`, which
requires the EROFS of Linux 5.4 or newer); without compression, the system (about 9.2 GB)
does not fit in the S20+ `super` (about 9 GB) together with the vendor. Samsung's tree
only had the 4.19 staging EROFS, disabled.

- **Source evaluated and discarded:** the HyperOS EROFS is the one from the Android common kernel
  (`android16-6.12`; Xiaomi does not publish `fs/`, since it is GKI). It uses about 100
  APIs absent from 4.19 (folios in 242 places, iomap, new mount API, xarray,
  new shrinker), and the extra features (LZMA, zstd, fragments) are not used by the
  HyperOS images. Reference copy in `out/kernel/cache/ack-6.12/`.
- **Imported, by user decision, from the StockMod kernel**
  (`At30c/SSM_990v2BYEXTREME`, commit `50782bcd1df5`, ExtremeKRNL base by ExtremeXT,
  same CIP 4.19.325). It supports `lz4_0padding`, `sb_csum`, `compr_cfgs` and
  `big_pcluster`, LZ4 only: it mounts the HyperOS format.
  - `10b902587` `fs/erofs` (5.10 LTS and fixes up to 2025; 47 origin commits
    listed in the message, with `Co-authored-by` for each author); removes
    `drivers/staging/erofs`, hooks it into `fs/Kconfig` and `fs/Makefile`.
  - `4ffb6705f` `attach/detach_page_private()` (Guoqing Jiang, cherry-pick with author).
  - `909250648` `lib/lz4` and `include/linux/lz4.h` updated (LZ4 1.9.x, in-place and
    ARM64 accelerator; 10 origin commits credited).
  - Reapplying EROFS commit by commit failed because the real order of the 47 commits
    could not be reconstructed without the full history; hence the bulk import.
- Fragment: `EROFS_FS`, `EROFS_FS_XATTR`, `EROFS_FS_POSIX_ACL`, `EROFS_FS_SECURITY`
  and `EROFS_FS_ZIP` enabled and checked.
- Verification: `fs/erofs/` and `lib/lz4/` (with `lz4armv8`) compile without errors or warnings
  with clang 21. Actual mounting of the images not tested (requires the kernel on the device).

## Test boots on HyperOS (21–22/11/2026)

Tree `out/kernel/merge-tree` (uncommitted), ExtremeKRNL's Android Clang 14 r450784d,
fragment `arch/arm64/configs/hyos990.config`. Build:

```bash
cd out/kernel/merge-tree
env HYOS_DEVICE=y2slte HYOS_CLANG_DIR=$PWD/../../tools/kernel/clang-r450784d \
    KERNEL_OBJECTS=$PWD/../build-cip-clang14 JOBS=6 ./build_kernel.sh
```

The test boot image is assembled by `scripts/cip_boot_test.sh` from the ExtremeKRNL boot
generated by the packager (`out/kernel/cip-teste/y2slte/base/boot.img`: the port's ramdisk, `fstab` and
command line), with the CIP DTB (`dtb.img`) and the AVB footer at the partition size. It is flashed
through TWRP with `adb exec-in "dd of=/dev/block/by-name/boot bs=4M" < boot.img`; the CIP
`dtbo.img` is identical to the ExtremeKRNL one. Logs of each boot in `out/diagnostics/cip-boot*/`
(`last_kmsg`, which is circular: the end of a long boot ends up at the beginning of the file).

| Boot | Symptom | Cause | Fix |
|---|---|---|---|
| 1 | `Odin Mode (DT Load Fail)`, `FDT_ERR_BADMAGIC` | boot assembled by hand without AVB footer; the old ExtremeKRNL footer stayed on the partition | AVB footer (`scripts/avb.sh sign … --fixed-size`) |
| 2 | loop; `hard LOCKUP on cpu 0` at 24 s | `fvmap_init`: misaligned wide read of the ACPM SRAM (ESR `0x96000021`) | `0012` (`volatile`, from ExtremeKRNL) |
| 3–4 | SError at 1.5 s in `__exynos_smc` | `SMC_SECCAM_INIT` writes to the CSIS0 SysMMU with `pd-csis` powered off | `0013` (secure camera disabled) |
| 5 | SError at 1.84 s in ABOX | `pd-aud` powered off | `0014` (domain logging) |
| 6 | same | genpd powered off the domains at 0.78 s | `0015` (hold the domains until `late_initcall_sync`) |
| 7 | init reboots at 4.4 s (`bootstrap-apexd-failed`) | without `CONFIG_BLK_CGROUP`, `SetupCgroups` fails | `0016` |
| 8 | `apexd-bootstrap` exits with status 1 after 20 s | 4.19 SELinux without sidtab hash and without `anon_inode` | `0017` (ExtremeKRNL SELinux, KernelSU hook preserved) |
| 9 | `tz_service` exits with status 1 every 5 s | `tzdev_check_version()` aborts `tzdev` initialization | `0018` (ExtremeKRNL `tzdev.c`, `TZIC` disabled) |
| 10 | `kernel BUG at fs/f2fs/data.c:280` at 13 s | double counter decrement left by the merge | `0019` |
| 11 | **boots** (#15) | — | — |

After the boot: `0020` (brightness; ExtremeKRNL's `ONEUI7_WORKAROUND` multiplies by 100 the
level that the SehLights bridge sends) and `0021` (`sec_ts` with StockMod's AOT/FOD adjustments, after a
report of AOD turning on by itself). Kernel #17 with both, not tested on the device.
`0022` (23/11): the log collector stops copying to DATA (`/data/hyos990-logs`); according to the
user's report, this caused an immediate kernel panic. The logs stay only on CACHE.

CIP ZIP (23/11/2026): `scripts/cip_boot_test.sh --atualizar-base --zip` replaces the base with the
`boot.img` of the packager's newest kernel ZIP (current port ramdisk and `fstab`; the previous base
is kept at `base/boot-<date>.img`) and generates `out/package/<device>/HyOS990_kernel_cip_<device>_<date>.zip`:
the same installer and the same DTBO as the ExtremeKRNL ZIP, with the CIP `boot.img`. It is installed through
TWRP like the regular kernel ZIP.

Validated live on #15: `sys.boot_completed=1`, SELinux `enforcing`, KernelSU-Next
(`ksud 3.4.0 (uapi: 4)`), cgroups and `thermal_message` (`0010`; casing 38.9 °C, ambient
48.0 °C). Pending: silence the domain logging of `0014`, reassess the secure camera
(`0013`) with `0015`, panic in `ufshcd_shutdown` on reboot, review other merged F2FS
hunks, validate audio, Wi-Fi, camera, fingerprint and Bluetooth.

Lesson for the merge: the differences that broke the boot were where ExtremeKRNL (Samsung +
`cip119`) already had fixes that the new tree lacked. Comparing the file with the
ExtremeKRNL one was the shortest path in every case.
