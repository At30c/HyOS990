# Official Samsung kernel source code (Exynos 990)

Assembled on 14/11/2026 from the official packages downloaded by the user from
opensource.samsung.com (the site blocks automated downloads). Nothing was compiled.

## Packages

Copies in `out/downloads/kernel/` (the originals remain in `~/Downloads`):

| Package | Content |
|---|---|
| `SM-G986B/SM-G986B_13_Opensource.zip` | Full source of the S20+ 5G at version `G986BXXUIHWH9` (Android 13): `Kernel.tar.gz`, without a top-level folder. |
| `SM-G986B/SM-G986B_13_Opensource_G986B*.zip` (9 packages) | Incrementals up to `G986BXXSNHYB1`. They contain the whole files that changed (inside `Kernel/`), to be extracted on top of the base. They are **cumulative from the base**: all files of each incremental are in `HYB1` (76 files), checked. |
| `SM-G985F/SM-G985F_SWA_13_Opensource.zip` | Full source of the S20+ LTE (y2slte), SWA region, from January 2024 (`Kernel.tar.gz` and `Platform.tar.gz`), without incrementals. |
| `SM-G985F/SM-G985F_13_Opensource.zip` and `SM-G985F_13_Opensource_G985FXXSGHWD4.zip` | From the `SM-G985F.zip` downloaded later by the user: EUR source of the 5F at base `G985FXXUGHWCG` and an incremental `HWD4` (7 files: Mali and sound), from April 2023. Tree in `out/kernel/src/g985f-HWD4/`. |
| `~/Downloads/SAMFW.COM_SM-G985F_ZTO_G985FXXSNHXL1_fac.zip` | 5F firmware `G985FXXSNHXL1` (26/12/2024), used as reference: `boot.img` and `dtbo.img` extracted to `out/analysis/kernel/g985f-HXL1/`. |

## Trees in `out/kernel/src/`

- `g986b-HYB1/`: base `HWH9` with the `HYB1` incremental on top. `HYB1`
  replaced 76 files and created none. Linux 4.19.87. The
  `exynos9830-y2sxxx_defconfig` is **identical** to the configuration embedded in the factory
  kernel of firmware `G986BXXSNHYB1` (6,664 lines; extracted to
  `out/analysis/kernel/config-fabrica-HYB1`). In other words, the tree matches the
  kernel of our firmware.
- `g985f-SWA/`: the 5F package as it came. Linux 4.19.87.
- **`exynos990/`: unified y2s and y2slte tree**, used from here on.

## Comparison 6B `HYB1` x 5F SWA

There are only 64 differences in about 74 thousand files:

- Exclusive to each model: defconfig (`exynos9830-y2sxxx` and
  `exynos9830-y2slte`), device trees (`exynos990-y2s_eur_open_*` and
  `exynos990-y2slte_eur_open_00/21`) and their lines in the device tree
  `Makefile`.
- 41 differing common-code files: 36 are in the `HYB1` incremental
  (2025 fixes that the 2024 5F SWA does not have); the other 5 are the
  `Makefile` (a comment), the device tree `Makefile`, `build_kernel.sh`
  (each model's defconfig) and a newer Mali driver header in the 6B.
- The defconfigs of the two models differ in a single option: `CONFIG_NETPM`
  (enabled on the 5F).

## How the unified tree was assembled

1. Copy of `g986b-HYB1` (the most recent common code).
2. Added from the 5F, unchanged: `arch/arm64/configs/exynos9830-y2slte_defconfig`
   and `arch/arm64/boot/dts/samsung/exynos990-y2slte_eur_open_{00,21}.dts` (self-contained
   overlays, without `#include`).
3. `arch/arm64/boot/dts/Makefile`: each model's device tree lines sit
   in a conditional block on `HYOS_DEVICE` (default `y2s`, the original
   behavior; `HYOS_DEVICE=y2slte` selects the 5F), so that each build generates the `dtbo`
   of a single model. `scripts/dtc/include-prefixes/arm64` is a symbolic link to
   `arch/arm64/boot/dts`, so there is a single `Makefile`.

Checked: against `g986b-HYB1`, only the edited `Makefile` and the three new
files; the y2slte files are identical to those of the 5F package.

## Pending items

- **Compiler:** the `Makefile` expects, in `toolchain/` (not included in the package),
  clang `r349610-jopp` and gcc `cfp-jopp-only` 4.9, Samsung internal
  variants with JOPP/CFP. The regular clang r349610 exists in AOSP, without JOPP; the
  usual alternative is a standard clang with CFP protection disabled in the
  configuration. Decide in the `kernel` stage.
- The assembly was done by hand; the build's `kernel` stage must reproduce it.

## Validation of the 5F against firmware `G985FXXSNHXL1`

Done on 14/11/2026 with the most recent 5F firmware downloaded by the user
(`SAMFW.COM_SM-G985F_ZTO_G985FXXSNHXL1_fac.zip`, Linux kernel
4.19.87-27102101 of 26/12/2024, built with the same clang r349610 as the 6B).

- **Configuration:** the one embedded in the 5F kernel (`config-fabrica-HXL1`, 6,664
  lines) is **identical** to `exynos9830-y2slte_defconfig`, which is the same in the SWA
  and EUR packages.
- **Device trees:** the 5F `dtbo.img` has two entries (`Y2SLTE EUR OPEN 00` and
  `21`). Compiled and decompiled with the same `dtc`, the `.dts` files of the **SWA package are
  identical** to the firmware entries; those of the EUR package (`HWD4`) are older
  and differ in 8 lines each.
- Conclusion: the 5F part of the unified tree (SWA defconfig and device trees)
  matches the most recent 5F firmware. **No more 5F packages need to be
  downloaded.** The common code comes from the 6B `HYB1` (February 2025), newer than the
  5F `HXL1` kernel.
- Comparison tool: a `dtc` 1.5.0 built from the kernel's own
  `scripts/dtc` (`flex`, `bison`, gcc with `-fcommon -DNO_YAML`) in
  `out/analysis/tools/dtc`, for analysis only; it is not part of the build.

## Maintenance of 4.19 after the end of official support

Surveyed on 14/11/2026.

- **kernel.org:** 4.19 reached end of support in December 2024, at version
  4.19.325. Samsung's tree is at 4.19.87, i.e. missing about 240
  stable fix releases.
- **OpenELA:** **does not maintain 4.19.** The official repository
  (`github.com/openela/kernel-lts`, updated on 05/11/2026) lists in its table only
  4.14 (extended until December 2024) and has only the branches `linux-4.14.y` and
  `linux-5.4.y`.
- **CIP (Civil Infrastructure Platform, Linux Foundation):** maintains 4.19 as
  SLTS until **January 2029**, with priority for x86, arm and arm64. Branch
  `linux-4.19.y-cip` in `git.kernel.org/pub/scm/linux/kernel/git/cip/linux-cip.git`;
  most recent version `v4.19.325-cip137`, of 13/11/2026, with fixes ported from
  a branch that tracks 5.10.271.
- The ExtremeKRNL in the user's fork (`At30c/SSM_990v2BYEXTREME`, Linux 4.19.325) is already
  based on CIP: it has `localversion-cip` = `-cip119` and `localversion-st` = `-st3`,
  18 versions behind the current one.
- Implication for the `kernel` stage: updating the Samsung tree to CIP
  would mean taking 4.19.87 to 4.19.325-cip137, with expected conflicts in
  Samsung's code. Decision pending with the user.
