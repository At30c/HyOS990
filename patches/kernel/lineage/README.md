# HyOS990 series for the LineageOS kernel

Own and imported patches applied in order by `scripts/lineage_kernel.sh` (`git apply`) on top of
`android_kernel_samsung_universal9830` `97369af7bbd6`. Built with `exynos9830_defconfig`,
`<device>.config` and the `hyos990.config` fragment of `0010`. GPL-2.0 like the files they change;
KernelSU-Next keeps its own license (GPL-2.0, `drivers/kernelsu/LICENSE`).

| Patch | Content | Origin |
|---|---|---|
| `0001` | A/B slot selection from misc, `/hyos990.ab` marker, slot suffix in the Samsung `/proc/cmdline` copy | ExtremeKRNL `0017`, `0020`, `0021` |
| `0002` | Xiaomi `hypsys_netlink` (HyperOS) | original HyOS990 series `0007`, `0008`; `drivers/Kconfig` entry adapted |
| `0003` | Xiaomi `thermal_message` with the Samsung `battery`/`ac` zones | CIP series `0010` |
| `0004` | KernelSU-Next legacy `e5f5ec998de8` (head of the `legacy` branch, 09/11/2026, 33 commits after `v3.4.0-legacy`) in `drivers/kernelsu` | CIP series `0001` |
| `0005` | `filter_count` in `struct seccomp` (the part of CIP `0002` this tree lacks; it already has `selinux_inode()`/`selinux_cred()`) | CIP series `0002` |
| `0006` | KernelSU manual hooks (exec, open, read_write, stat, input, reboot, SELinux avc) | original HyOS990 series `0013`; `drivers/Kconfig` entry adapted |
| `0007` | KernelSU: append the init rc on a short read at EOF (Android 17 init) | `patches/kernel/extremekrnl/kernelsu/0001` |
| `0008` | CACHE log collector, boot timer (300 s), failures to fastboot, reboot redirection; **no copy on DATA** (it caused kernel panics on reboot/shutdown) | ExtremeKRNL `0001`, `0003`, `0004`, `0006`–`0011`, `0013`, `0014` |
| `0009` | `CONFIG_KEXEC` and the ShitBootloader kexec diagnostics (checkpoints, INFORM3 and DRAM initcall trace) | ExtremeKRNL `0015`, `0016`, `0018`, `0019`, `0022` |
| `0010` | `arch/arm64/configs/hyos990.config`: `KSU`, `KSU_MANUAL_HOOK` (no kprobes), `KSU_ALLOWLIST_WORKAROUND`, `MI_HYPSYS_NETLINK` | own |
| `0011` | Failures, critical services and the boot timer go to recovery again (bootloader/fastboot requests converted), replacing the fastboot destination of `0008` (user decision, 26/11/2026) | ExtremeKRNL `0023` |
| `0012` | `drivers/misc/hyperos_perf`: HyperOS perf hints (forwarded by the vendor perf HAL through `/dev/hyperos_perf`) as timed PM QoS floors (A76/M5, Mali, MIF) and EMS boosts per behaviour class; tunables, enable switch and per-hint counters in `/sys/kernel/hyperos_perf` (`CONFIG_HYOS_PERF`, `docs/hyperos-perf/`) | own |
| `0013` | `drivers/xiaomi/millet`: Xiaomi Millet frozen framework for the HyperOS GreezeManager (netlink 29, binder/signal/TCP events of frozen apps, cgroup v2 freezer aware; `<linux/millet_hooks.h>` keeps the hooks apart from the Samsung `freecess.h` names), `docs/millet-exynos.md` | Xiaomi sm8250 sources (GPL-2.0, guchao1@xiaomi.com), adapted
| `0014` | `hyperos_perf`: thermal scenes from `thermal_message/sconfig` (per-scene PM QoS caps, scene counters) and the uniperf hints `0x11A0`/`0x11C0` | own |
| `0015` | kexec progress of the old kernel and the last contended spinlock (address, owner value, callers) in the ramoops tail, printed on the next boot; the DRAM trace of `0009` rewritten without `ioremap()` (arm64 refuses RAM, so it never wrote) | own |
| `0016` | kexec diagnosis: with ShitBootloader stage 240, a kernel-mode external abort parks the CPU with FAR/ESR/ELR/LR/SP in x0-x4 and the physical page of FAR in x6 (read from the Samsung reset summary) instead of die() spinning on die_lock | own |
| `0017` | pmucal: skip the `lpm_init` PMU defaults on a ShitBootloader kexec boot (`sbl.kexec=1`): after a Samsung kernel, its CMU HCHGEN read (offset 0x840) is a synchronous external abort | own |
| `0018` | kexec: power on every Exynos power domain switched off by runtime PM, parents first, before starting the next kernel (weak `hyos_kexec_prepare_hardware()` in `kernel_kexec()`, overridden by `exynos-pd.c`); the next kernel reads each domain CMU early (CMU_DSP abort seen with `0016`) | own |
| `0019` | CACHE log collector: `boot_id` and `boot=waiting\|confirmed\|timeout` in each slot, plus a copy when Android confirms the boot, so the ShitBootloader judges the previous boot from CACHE instead of `/proc/last_kmsg` | own |
| `0020` | camera: `ois_mcu_probe` fails with -ENODEV instead of dereferencing a camera core that did not probe (panic seen in a kernel started by kexec) | own |
| `0021` | `CONFIG_HYOS_LOADER` (only in the ShitBootloader loader kernel, `configs/kernel/lineage/loader.config`): no CACHE log collector or boot timer, ACPM without the ABOX routing read when there is no sound, and on kexec the DECON stops its DMA but leaves DSIM and the panel on so the real kernel finds it initialized as after S-Boot | own |
| `0022` | pinctrl-exynos: every GPIO EINT starts masked and not pending, and the shared handler is requested after the per-bank IRQ domains (a pending EINT inherited through kexec dereferenced a NULL domain) | own |
| `0023` | Under the ShitBootloader loader (`sbl.kexec=1`), the automatic failure reboots of `0011` (bootloader/fastboot requests, `recovery,<reason>`, the boot timer) restart normally, so the loader counts the failed boot and rolls back; a plain `recovery` and kernels without the loader are unchanged | own |
| `0024` | `hyos990.config`: `VSOCKETS`, `VIRTIO_MMIO` (only selects the virtio core) and `VIRTIO_VSOCKETS`: AF_VSOCK for the Android 17 Perfetto `traced`, which always opens a vsock producer endpoint and otherwise exits and restarts every ~5 s (`docs/battery-20261203.md`) | own |
| `0025` | `sec_ts` (Y79A): the low power sensitivity defaults to 1 and is written on every low power entry. The firmware forgets it on a chip reset and only uses it at the entry, while userspace sends it only on the wakefulness changes system_server sees; double tap and the reader press stopped intermittently (`docs/d2tw-aod-samsung.md`) | own |
| `0027` | `hyperos_perf`: a release keeps the class floors for 300 ms (explicit locks still end at once); GPU floors 702 MHz for scroll and animation, 455 MHz for touch. The floors were dropped at finger up, just before the heavy frames (control center blur, app exit): 572/702 MHz were active in 3% of a gesture test (`out/diagnostics/gpu-boost-20261216`) | own |
| `0028` | `exynos_tmu_v2`: the driver does not probe in the ShitBootloader loader kernel (`CONFIG_HYOS_LOADER`). The loader registering the thermal zones with the APM firmware before the kexec left the real kernel's CPU, ISP and NPU sensors at the 10 C minimum after its first deep suspend; booted directly, the same kernel kept real readings | own |
| `0029` | `decon`: in the ShitBootloader loader kernel, `decon.kexec_keep_config=1` (written by ShitBootloader 0.3.3 only before a one-shot test kernel) stops the DECON without its software reset, so the display output, DSIM interface and DSC stay for a kernel that only restarts the scan-out (HyAndSSM 6.18 bring-up). Slot kexecs keep the reset | own |
| `0030` | `hyos990.config`: `CRYPTO_LZ4`. The vendor writes `lz4` to the zram `comp_algorithm`, which needs the crypto API algorithm (the LZ4 library used by EROFS is not enough); zram stayed on lzo-rle, slower on every swap-in (`devices/y2slte/AGENTS.md`, 18/12/2026) | own |
| `0032` | `vmstat`: the `nr_indirectly_reclaimable` name is back in `vmstat_text`. The enum still has `NR_INDIRECTLY_RECLAIMABLE_BYTES` but its name was missing, so every `/proc/vmstat` line from `nr_kernel_misc_reclaimable` on showed the previous counter ("drop_pagecache" was pgrotated, "pgscan_direct" was pgscan_kswapd) and lmkd and the HyperOS memory service read wrong values (`devices/y2slte/AGENTS.md`, 18/12/2026). The `0031` drop_caches diagnostics, built for one test kernel, showed no writer at all and was dropped | own |
| `0033` | `/dev/xr_fbt`, the HyperOS thread QoS device, on the Samsung EMS scheduler: the threads `SchedBoostService` marks while an animation runs prefer the fast cores, get a 60% util and frequency margin and preempt the others. Live tunables in `/sys/module/xr_fbt/parameters`. Needs `vendor/Xiaomi thread QoS device` for the node. See `docs/hyperos-perf/thread-qos.md` | own |
| `0034` | backlight: no uevent for a brightness written by userspace. The Composer HAL writes it on every step of the automatic brightness and ueventd spends about 7 ms of cpu on each one (`devices/y2slte/AGENTS.md`, 19/12/2026) | own |
| `0035` | `xr_fbt`: a drawing thread (levels 8 and 9) takes an idle Mongoose core, then an idle fast core, then the fast core with the most room (the PERF policy compared the capacity at the current clock and could pick a little core); after `SchedBoostService` releases it, it keeps that placement while it keeps drawing (sleeps shorter than `sticky_ms`, 1000 ms), without margins or preemption. For the Hyper Island, which keeps drawing after its opening boost. Tunables `prime_first`, `sticky_ms`, counter `stickies`. Tested on y2slte as a one-boot test kernel (28/12/2026, `docs/hyperos-perf/thread-qos.md`) | own |

Not needed with this kernel (already present): `epoll_pwait2`, capabilities 38–40, `close_range`,
`pidfd`, `cgroup.kill`, `path_umount`, the `gpu_mem_total` tracepoint (`CONFIG_TRACE_GPU_MEM=y`),
and the `sec_ts` AOT/FOD commands (`aot_enable`, `fod_enable`, `aod_enable` in `sec_ts_univ`).
Left out on purpose: the ExtremeROM brightness x100 workaround (with the LineageOS vendor the
brightness goes through the HWC3) and the ExtremeKRNL build orchestration patches.

## Git branch (29/11/2026)

The same tree is published as the `lineage` branch of `At30c/HyOS990-kernel` (public since 29/11/2026,
with LineageOS credited in `HYOS990.md` and the repository description; the default branch,
replacing `cip-merge`): a base commit with the LineageOS tree at `97369af7bbd6` (no
history, the local source is shallow), one commit per patch above (patches `0013`/`0014` with the
author `At30c <At30c@users.noreply.github.com>`, since `git am` needs an e-mail) and `HYOS990.md`
(build and credits). Checked identical to the tree `scripts/lineage_kernel.sh` builds. Built
locally in `out/kernel/hyos990-kernel-repo`. Update it when the series changes.
