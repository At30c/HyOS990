# Newer kernel for the Exynos 990: feasibility study (read-only)

Started 14/12/2026 at the owner's request: could the S20+ move from the LineageOS 4.19 kernel to a
newer one (the android17-6.18 GKI line or later) by taking drivers from kernels of chips close to
the Exynos 990? Nothing here was built or flashed. Sources fetched for reading only into
`out/analysis/kernel-study-20261214/` (sparse or tree-only clones).

## State of newer kernels on related chips (14/12/2026)

| Tree | Kernel | Relevance |
|---|---|---|
| Upstream Linux | 7.x | Exynos 990 platform, clocks and S20/Note20 device trees; no y2s/y2slte board seen |
| omnipha/linux-samsung-s20-note20-exynos990 | 7.3.8 | Note20 Ultra measured (UFS, simpledrm display, touch, Wi-Fi, BT, USB gadget, Panfrost G77); no modem, audio, camera capture; Debian, not Android |
| Bentlybro/z3s-mainline-linux | 6.12 | S20 Ultra: also cpufreq on 8 cores, charging; modem, cameras, fingerprint not done |
| Redminote11tech/exynos9820-mainline-android | 7.2-rc2 | Exynos 9820 (S10+) booting Android 16: encrypted /data with TEEGRIS tzdev, fingerprint through TEEGRIS, ABOX audio, MFC v13, DECON KMS, Panfrost/PanVK; RIL and camera TODO |
| derekross/linux-omarchy-mobile | 7.3-rc6 | carries Google's cpif (gs201, S5100-family PCIe modem) on 7.3 |
| gs101-mainline/linux | 6.18, 7.0, 7.2 branches | no cpif in any branch (the gs101 cpif port is not published) |

No Android kernel newer than 4.19 exists for the Exynos 990 itself.

## TEEGRIS (tzdev)

- 990 (our LineageOS 4.19): `drivers/misc/tzdev`, 75 files, ~14.4k lines, driver code 3.0.0
  (`TZDEV_DRIVER_CODE`), `CONFIG_TEEGRIS_VERSION=4`; its `core/sysdep.h` covers kernels up to 4.13
  only. The version check SMC is defined but not called.
- 9820 on 7.2: `drivers/misc/tzdev`, 67 files, ~11.6k lines, the same driver code 3.0.0 (older
  layout, no `TEEGRIS_VERSION` option), `sysdep.c` updated for 6.5+ (`get_user_pages_remote`).
  It calls `tzdev_smc_check_version()` and, like Samsung's own code, treats `-ENOSYS`/`-EINVAL`
  ("version is not compatible. Not critical, continue") as non-fatal.
- On our CIP 4.19.325 kernel the same check aborted tzdev (docs/kernel-cip.md, item 9): TEEGRIS
  answers that it does not know the Linux version, and only drivers that stop there fail.
- Exynos 2200 uses TEEGRIS 5.0.0 (ANSSI-CC-2023-71 security target), so tzdev from newer Samsung
  chips is not a drop-in for the 990's TEEGRIS 4.
- Conclusion: feasible. Port the 990's own tzdev (TEEGRIS 4 protocol) to the new kernel APIs, using
  the 9820 7.2 `sysdep` changes as the guide, and keep the version check non-fatal.

## Modem (cpif, Exynos Modem 5123 over PCIe)

- 990: `drivers/soc/samsung/cpif`, 58 files, ~25.5k lines, `CPIF-20210901R1`, `SEC_MODEM_S5100`,
  `LINK_DEVICE_PCIE`, firmware boot over SPI (`BOOT_DEVICE_SPI`), `CP_PKTPROC_V2`.
- gs201 on 7.3-rc6: `drivers/soc/google/cpif`, 58 files, ~23.2k lines, `CPIF-20220408R1`, with
  `modem_ctrl_s5100.c` and `s51xx_pcie.c` (the same external-modem control) plus a 7.x
  compatibility layer (`cpif-compat.h`, `pcie-gs201-compat.c`).
- Only in the 990 driver: `boot_device_spi.c`, `cp_btl.c`, `mcu_ipc.c`, `link_ctrlmsg_iosm.c`,
  `link_device_memory_sbd.c`, `link_rx_zerocopy.c`, `mbim_io_device.c`, `modem_ctrl_s5000ap.c`,
  clat/tethering/qos/argos helpers.
- ioctls (the interface of the vendor's `cbd`/`rild`): 24 in the 990 driver, 28 in gs201's,
  19 identical. Only in the 990: `IOCTL_GET_BTL_SIZE`, `IOCTL_SET_INTERNET_PDN_CID`,
  `IOCTL_SET_MULTIPLE_PDN_INFO`, `IOCTL_SET/GET_IP_PACKET_FILTERS`. Numbers 0x59 and 0x60 mean
  different calls in the two drivers: a port must keep the 990's table, the one the Samsung RIL in
  the vendor uses.
- The PCIe host itself already works on mainline Exynos 990 trees (BCM4375 Wi-Fi over PCIe on the
  S20 Ultra and Note20 Ultra), which the modem's PCIe channel would build on.
- Conclusion: feasible. Start from the gs201 7.3 cpif (S5100 control and the 7.x compat layer),
  add back the 990-only pieces (SPI boot, BTL, the RIL ioctls) from our 4.19 tree.

## GPU (Mali-G77)

- 990 today: kbase Valhall r38p1 (`drivers/gpu/arm/bv_r38p1`, ~148k lines, Arm, built-in) and the
  vendor's `libGLES_mali.so` r38p1-01bet0: a matched pair. The vendor's gralloc and our AIDL
  graphics shim allocate through ION, which no longer exists after 5.10 (dma-heap replaced it).
- Path A, keep the Arm driver: port kbase r38p1 to the new kernel, or move both kbase and the
  userspace blob to a newer Valhall JM release (the Pixel 6's G78 one is the closest). Keeps the
  Exynos gralloc/HWC buffer formats our camera (MIVI adapter) and Wi-Fi Display rely on, but every
  ION user (gralloc, camera, MFC, WFD) needs a dma-heap path.
- Path B, open drivers (what the 9820 does): Panfrost in the kernel (accepts Valhall JM through
  `arm,mali-valhall-jm`; G77 works on the S20 Ultra and Note20 Ultra mainline trees with a Mesa
  G77 model entry), Mesa (GLES 3.1, PanVK Vulkan 1.3 on the 9820's G76), minigbm, drm_hwcomposer.
  Replaces the Samsung graphics HALs; the camera adapter and WFD would need the new buffer stack.

## Display

- 990 today: Samsung DPU 3.0 fbdev driver (`drivers/video/fbdev/exynos/dpu30`, ~69k lines) plus
  the panel drivers (`panel/`, ~694k lines with tables; the S20+ panel is `s6e3hab`), driven by the
  Exynos HWC3 composer: several hardware layers, 120 Hz modes, mDNIe, HDR.
- 9820 on 7.2: `drivers/gpu/drm/tiny/exynos9820-decon-kms.c` (~1.1k lines, GPL-2.0, adapted from
  pulpoff/linux-beyond0lte), a "handover" driver: it keeps the DECON0 + IDMA + DSIM0 pipeline
  S-Boot leaves running in command mode and only flips buffers, one plane, RGB formats, 60 Hz with
  hardware TE vblank. No overlay planes, no mode switch, no panel bring-up from scratch.
- For the S20+: a handover driver is the fast way to a picture (the S20 Ultra and Note20 Ultra
  trees use a simpler framebuffer handover), but 120 Hz, HDR and hardware composition need a real
  DPU driver: port dpu30 to DRM, or start from a Samsung DRM DPU driver of a later Exynos (not yet
  checked which Exynos generation moved to DRM and how close its DPU is to the 990's).

## Audio (seen in passing)

- 9820 on 7.2: `sound/soc/samsung/exynos9820-abox.c` (~2.8k lines, GPL-2.0), "firmware-less
  RDMA/WDMA/UAIF" (ABOX DMA only, without the ABOX DSP firmware) with its own audio HAL
  (`android/audio_hw_exynos9820.c`). The 990's audio HAL in the vendor expects the full ABOX
  driver, so the same trade applies: simpler open stack or a port of the Samsung driver.

## What the 9820 shows overall

The 9820 reached Android 16 on 7.2 by replacing the Samsung HALs with small open ones (Mesa,
drm_hwcomposer, minigbm, its own audio, V4L2 OMX for the MFC, sensors, vibrator, Bluetooth) over
simplified kernel drivers. For HyOS990 that trade costs what the vendor HALs give today (Exynos
HWC, 120 Hz, the camera HAL3 the MIVI adapter runs on, ION buffers for WFD). The deciding question
for the next step: keep the Samsung vendor (port its kernel drivers and add dma-heap paths) or
move to an open graphics/audio stack like the 9820.

## Next blocks to study

MFC (990 MFC against the 9820's v13 V4L2 port), which later Exynos moved its DPU to DRM, camera ISP.

## Credits

Everything this study reads, quotes or may reuse keeps its authorship, origin and license. If the
port goes ahead, each reused file keeps its original copyright header, and the commit, the
module README and this table name where it came from (rule of the project: third-party code,
patches and protocols are always credited).

| Work | Author(s) | Origin | License |
|---|---|---|---|
| tzdev (TEEGRIS driver), 990 and 9820 copies | Samsung Electronics Co., Ltd. | LineageOS `android_kernel_samsung_universal9830` (990); Redminote11tech/exynos9820-mainline-android (9820) | GPL-2.0 (file headers) |
| tzdev port to Linux 7.2 (`sysdep.c` changes) | Redminote11tech | https://github.com/Redminote11tech/exynos9820-mainline-android | GPL-2.0 (kernel tree; `COPYING`/`LICENSES` not opened) |
| Exynos 9820 mainline Android work the above builds on | chiffathefox, tannerbruhn, omnipha, pulpoff (as credited in its README) | linked from the repository README | kernel GPL-2.0 (not verified per file) |
| cpif (Samsung modem interface), 990 copy | Samsung Electronics | LineageOS `android_kernel_samsung_universal9830` | GPL-2.0 |
| cpif, gs201 copy on Linux 7.3 | Samsung Electronics and Google (driver); carried to 7.3 in PR #144 "Modem on gs201: the CP PCIe link and cpif" | https://github.com/derekross/linux-omarchy-mobile (Derek Ross) | GPL-2.0 / GPL-2.0-only (SPDX) |
| exynos9820 DECON0 handover KMS driver (`drivers/gpu/drm/tiny/exynos9820-decon-kms.c`) | Redminote11tech, adapted from pulpoff/linux-beyond0lte | Redminote11tech/exynos9820-mainline-android | GPL-2.0 (SPDX) |
| exynos9820 firmware-less ABOX driver (`sound/soc/samsung/exynos9820-abox.c`) | Redminote11tech | same repository | GPL-2.0 (SPDX) |
| Panfrost (kernel) | upstream Linux DRM Panfrost authors | Linux kernel | GPL-2.0 |
| Mesa Panfrost / PanVK | Mesa project | https://mesa3d.org | MIT |
| Mali kbase r38p1 (990, referenced) | Arm Ltd. (Samsung platform glue) | LineageOS `android_kernel_samsung_universal9830` | GPL-2.0 |
| DPU 3.0 and panel drivers (990, referenced) | Samsung Electronics | LineageOS `android_kernel_samsung_universal9830` | GPL-2.0 |
| tinycbd (Shannon s5123 CP boot daemon, referenced only) | m8l8th814n-eng | https://github.com/m8l8th814n-eng/tinycbd | not checked |
| gs101 mainline tree (referenced only) | gs101-mainline project | https://github.com/gs101-mainline/linux | GPL-2.0 (kernel) |
| Exynos 990 mainline status data | omnipha; Bentlybro | the two repositories below | not checked |
| Upstream Exynos 990 / Galaxy S20 support | Igor Belwon, Umer Uddin (mentallysanemainliners); review by Krzysztof Kozlowski | linux-samsung-soc mailing list | GPL-2.0 |
| TEEGRIS 5.0.0 on Exynos 2200 (fact only) | Samsung, ANSSI certification | ANSSI-CC-2023-71 security target | public document |

## Sources

- https://github.com/Redminote11tech/exynos9820-mainline-android (commit 57815ef, 13/12/2026)
- https://github.com/derekross/linux-omarchy-mobile (commit 228a387, 11/12/2026)
- https://github.com/gs101-mainline/linux (branches gs101-6.18, gs101-7.0, gs101-7.2)
- https://github.com/omnipha/linux-samsung-s20-note20-exynos990
- https://github.com/Bentlybro/z3s-mainline-linux
- https://github.com/m8l8th814n-eng/tinycbd
- https://messervices.cyber.gouv.fr/visas/ANSSI-CC-2023-71-cible.pdf (TEEGRIS 5.0.0 on Exynos 2200)
