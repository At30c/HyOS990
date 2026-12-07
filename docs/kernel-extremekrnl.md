# Migration to ExtremeKRNL

On 15/11/2026, at the user's request, the default kernel moved from the HyOS990/CIP tree
to the ExtremeKRNL used in ShitStockModOrSomething. The user reported no
boot with the previous kernel; the available logs did not show the cause.
The migration must not be presented as an already proven boot fix.

## Origins and patches

- Kernel: ExtremeKRNL, by ExtremeXT, fork `At30c/SSM_990v2BYEXTREME`, commit
  `50782bcd1df54149c72e2e75c48f0573885d7108` (4.19.325).
- Series: `At30c/ShitStockModOrSomething`, commit
  `761303b7e14ef6ebf1a137f48c6545c306cf9966`, folder
  `platform/exynos990/patches/extremekrnl/`: 33 kernel patches and one KernelSU patch.
  Imported unchanged, with headers/authors, into
  `patches/kernel/extremekrnl/`; hashes in SHA256SUMS.
- KernelSU-Next: since 19/11/2026, at the user's request, the builder uses
  `v3.4.0-legacy` (`8af3d4fec33be32fa5d3f8dae4f380fac45bf2cd`, UAPI 4), the counterpart of the
  installed Manager v3.4.0; with the original gitlink (`a54e4fa`, `v3.2.0-legacy-14`,
  UAPI 2) the Manager showed "Kernel update required". The catalog keeps both:
  `HYOS_EXTREMEKRNL_KSU_GITLINK` (checked in the clone) and `HYOS_EXTREMEKRNL_KSU_COMMIT`
  (used). The preparer switches the submodule to the used commit in its own tree,
  `out/kernel/extremekrnl-ksu-<12 digits>`; `extremekrnl` (e5f5ec9) and
  `extremekrnl-ksun-original` (a54e4fa) are preserved. KernelSU-Next is used
  unchanged: the archived `module_rc` patch (ShitStockMod's `ksu-patches/0001`)
  would become applicable at that revision, but it is not applied.
- `scripts/extremekrnl.sh` is derived from the fork/UN1CA integration, authored by
  Salvo Giangreco, GPL-3.0-or-later, with origin and adaptations in the header. The fork's
  patches keep At30c/Ats0c_ and other authors where indicated. The kernel license
  is preserved in the source under out/.

Commits and URL are centralized in `scripts/dependencies.sh`. No automatic branch
update. The preparer validates hashes, applies in order and recognizes a patch that is
already incorporated (0003 capabilities already exists in the base). The receipt keeps the applied series and diff;
unexpected later changes cause an error and are preserved,
without a destructive reset. KernelSU's Kbuild modifies some sources automatically;
the runner records those changes after it runs, including on interruption.

## Build and interface

```bash
./build.sh y2slte kernel
./build.sh y2s kernel
# Only prepare and check the configuration:
scripts/kernel.sh --device y2slte --config-only
```

- Default source: `out/kernel/extremekrnl/`. `--kernel-source`/`--source` must
  point to the same pinned revision, clean on first preparation.
- Objects: `out/kernel/build-extremekrnl/<target>/`, separate from the CIP objects.
- Image configuration: `exynos9830_defconfig`, `y2s.config`, `ksu.config` and
  `ksu_manual.config`, as in StockMod's main build. Both targets use
  this configuration; only the LTE device trees use `y2slte.config`.
- The HyOS990/CIP fragment is no longer applied automatically. `--fragment` still
  accepts an explicitly given optional adjustment, which goes through checking.
  The Xiaomi hypsys interface of the previous kernel is not imported by this migration.
- Uses the original Android Clang/LLVM 14 r450784d, installed by `./build.sh deps`
  in `out/tools/kernel/clang-r450784d/`. All LLVM executables, HOSTCC and
  HOSTCXX come from that package; there is no fallback to the system clang. The change
  replaces the initial use of clang 21 recorded in the history below.
- DT tables follow the order and the custom0/custom1 values of the original files in
  `build/dtconfigs/`, packed by `scripts/bootimg.sh`, without running the tree's
  mkdtimg/mkbootimg binaries or introducing Python.
- Outputs compatible with package: Image, dtb.img, dtbo.img, config, boot.img,
  origin.txt and SHA256SUMS; y2s also generates dtbo_lte.img, unless --no-lte-dtbo.
  boot.img uses the Samsung SM-G986B base; package inserts the port's fstab into the ramdisk.
- An interrupted build leaves `.hyos-kernel-incomplete`; package refuses to use
  that output so as not to package an old Image/DTBO with a new configuration.

The previous tree, the HyOS990 patches and their documents remain as history,
not used by default. The previous LTE artifacts were saved in
`out/kernel/legacy-cip/y2slte/` during the migration (the configuration in that folder had already
been regenerated during preparation; the images are still the previous ones).
Do not delete the old tree automatically nor flash images to the device.

## Checks and limits of this delivery

The 34 imported files match the originals and SHA256SUMS. The KernelSU
patch failed with the old gitlink and applied fully at the pinned revision;
the kernel series was prepared successfully and the LTE configuration was generated.
A partial real build with clang 21 was started and interrupted; an
initial attempt exposed a missing unsuffixed llvm-nm, fixed by passing LLVM_NM/LLVM_AR.
The user later dropped the build; it was neither restarted nor completed.

`tests/test_kernel.sh` uses a simulated make, without compiling: it checks the common Image,
KernelSU, per-target overlays with the original custom values (including CRLF),
SHA256SUMS and the incomplete-build marker. Build/package are tested separately.
Syntax and tests do not show that the kernel compiles fully with clang 21
nor that it boots HyperOS. No new kernel package was flashed.

## Original Clang and cleanup (15/11/2026)

At explicit request, the system clang was replaced by the package from the tree's original
build.sh: Android clang 14.0.6, r450784d, tag android-13.0.0_r13.
URL and SHA-256 centralized in the catalog; package hash obtained over HTTPS:
`1700055d4bc494382326774dbd5f5ecfaa2893002c85c7f5da0ede635f5e4d58`.
This hash was computed at the initial download, not compared with a checksum published
independently by AOSP. Since 07/12/2026 the pin is the digest of the extracted tree instead
(`70f40583227b77c7b3a28fabd3bbf95eb9aea60ac0361934fdf00576f0b61d4c`): googlesource generates
`+archive` tarballs on request and the gzip bytes changed (a new download gave `4043d5ae...` with
the same build 8490178), so the archive hash broke fresh installs. The archive must be a complete
gzip, is extracted into staging and nothing is run before the tree digest matches. The receipt checks the regular files and link targets of the tree,
including the libc++ runtime. Kernel and host tools use exclusively
the package's executables. It does not replace the system LLVM used by other groups.

Objects/images from out/kernel/build, build-extremekrnl, out and legacy-cip were
moved to the trash at the user's request, preventing reuse. Sources, patches,
logs and existing ROM packages were preserved. The trash still takes up space
on the partition until emptied. No kernel build was started in this
change; the runner tests use a simulated make and compiler.
