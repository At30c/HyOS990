# Kernel backports for Android 17

Done on 14/11/2026 on Samsung's official unified tree (Linux 4.19.87,
`out/kernel/src/exynos990`, git repository with the base at commit `b5c6cf7`).
Patches in `patches/kernel/hyos990/`, with the original author of each change.

**Nothing was tested on the device and the kernel was not built in full.** The
check was done by compiling the affected files in isolation (see
"How it was verified").

## Ported

| # | Patch | Origin | Reason in Android 17 |
|---|---|---|---|
| 1–3 | `0001`–`0003` capabilities 38 to 40 | `980737282232`, `a17b53c4a4b5`, `124ea650d307` (Linux 5.8/5.9), applied unchanged | `zygote_next` (Rust) aborts processes without `PR_CAPBSET_READ(CAP_PERFMON)` |
| 4 | `0004` `close_range()` | `278a5fbaed89`, `60997c3d45d9` (5.9), `582f1fb6b721` (5.11) | bionic's `posix_spawn`; slow without it |
| 5 | `0005` `pidfd_send_signal()`, `pidfd_open()`, `poll()` | `3eb39f47934f` (5.1), `b3e583825266` (5.2, only `pidfd_fops`), `32fcb426ec00`, `b53b0b9d9a61` (5.3) | `lmkd` and `system_server` kill processes without PID reuse risk |
| 6 | `0006` `cgroup.kill` | `661ee6280931` (5.14) | `libprocessgroup` kills groups at once |
| 7–8 | `0007`–`0008` `hypsys_netlink` | Xiaomi, `MiCode/Xiaomi_Kernel_OpenSource` `popsicle-w-oss` `45705be1220b`; only `#include <linux/module.h>` added | HyperOS `hypsys_system` |
| 9–11 | `0009`–`0011` tracepoint `gpu_mem_total` | `bbd9d05618a6`, `386c82a70319` (5.8); option with menu text, as in the Android common kernel | `gpuMem.bpf`; Samsung's Mali driver already emits the event |
| — | `0000` device tree `Makefile` | HyOS990 | `dtbo` selection by `HYOS_DEVICE` (unified y2s/y2slte tree) |

New system calls: `pidfd_send_signal` (424), `pidfd_open` (434) and
`close_range` (436), with the Linux numbers, in the arm64 64-bit and 32-bit
tables (`__NR_syscalls` and `__NR_compat_syscalls` = 437; the empty range falls into
`sys_ni_syscall`).

Configuration (`configs/kernel/hyos990.config`, 26 options, all checked after
`merge_config.sh`): BPF JIT, `NET_ACT_BPF`, `XDP_SOCKETS`, vsock
(`VIRTUALIZATION`, `VSOCKETS`, `VHOST_VSOCK`, for perfetto's `traced`),
`TRACE_GPU_MEM`, `MI_HYPSYS_NETLINK`, the official 4.19 requirements and CFP/JOPP
disabled (required by the public compilers).

## Already present in Samsung's tree (no backport needed)

- **BPF hooks `recvmsg4/6`** (`BPF_CGROUP_UDP4/6_RECVMSG` = 19 and 20): the tree already
  has the backport from the Android common kernel (enum, macros, `syscall.c`,
  verifier, `filter.c`, `udp.c`). The previous assumption, in
  `docs/kernel-requirements-android17.md`, that they were missing was wrong.
- **`/proc/<pid>/reclaim`** (`CONFIG_PROCESS_RECLAIM=y`): it is the alternative that
  Android uses to compact cached apps when `process_madvise` does not exist.

## Not ported: risky or unnecessary

| Item | Situation in Android 17 without it | Why it was left out |
|---|---|---|
| **Legacy KernelSU-Next** | No root | User decision pending: on the S20+, ExtremeKRNL only makes it work by disabling Samsung's protections (uH, RKP, credential KDP) and inserting manual hooks in 7 files (`exec.c`, `open.c`, `read_write.c`, `stat.c`, `input.c`, `reboot.c`, SELinux). Under rule 12, the KernelSU code would be downloaded by the build, pinned at commit `e5f5ec9`, without going into the patches. |
| `MADV_COLD`, `MADV_PAGEOUT`, `process_madvise` | Compaction via `/proc/<pid>/reclaim`, already present | Touches memory management, heavily changed by Samsung; the feature has a working alternative |
| cgroup v2 freezer and `BINDER_FREEZE` | `CachedAppOptimizer` disables the freezer ("Freezer disabled"): higher battery drain | Large (Linux 5.2 and 5.11/5.12) and touches binder, which Samsung modified (freecess hooks). Alternative to study: Samsung's freecess, and HyperOS millet on top of it |
| binderfs | `init.rc` does not mount `/dev/binderfs`, but `/dev/binder`, `/dev/hwbinder` and `/dev/vndbinder` exist as devices; binder works | Large and touches Samsung's binder; optional features detected through `/dev/binderfs/features` stay disabled |
| fs-verity | Features that depend on it are unavailable | Large subsystem, integrated with ext4 and f2fs |
| `userfaultfd` (enable) | ART uses the old GC (concurrent copying), which is still in Android 17 | Enabling it would make ART choose the new collector, which depends on `userfaultfd` features later than 4.19 |
| Modern BTF and the fork's BPF patches `0004`–`0009`/`0013` | Unknown | Public AOSP only loads BTF from 5.10 onward; confirm with the port's `netbpfload` |
| `process_mrelease`, `clone3`, `openat2`, `faccessat2`, `io_uring` | Have alternatives in Android (`lmkd` probes `process_mrelease`; bionic falls back to the old calls) | No proven need |
| `memory_recursiveprot` | Android tries to mount cgroup v2 without the option | Unnecessary |

What remains outside the kernel and requires work in the port: the version locks of the
HyperOS `netbpfload` (5.4/5.10/5.15) and the 4.19 variants of `ingress/stats` and
`egress/stats` in `netd.o` (see `docs/kernel-requirements-android17.md`).

## How it was verified

- Downloading AOSP's clang r349610 and gcc 4.9 and installing
  `binutils-aarch64-linux-gnu` and `llvm` through apt were blocked by the
  permission system in this session. The check used the **system clang 21**, in a copy
  of the tree (`out/kernel/check-tree`, branch `verificacao`; worktree removed on 15/11/2026, the branch remains) in which `vdso_prepare`
  was disabled, because the LLVM assembler does not assemble the 4.19 vDSO.
- Configuration: `exynos9830-y2sxxx_defconfig` plus the fragment, with
  `SEC_BUILD_CONF_VENDOR_BUILD_OS=13`. Command line with `CC=clang`,
  `CLANG_FLAGS=--target=aarch64-linux-gnu`, `HOSTCFLAGS=-fcommon` and, only for
  incompatibilities of clang 21 with unchanged code, `-march=armv8.2-a`,
  `-Wno-default-const-init-unsafe`, `-Wno-error=unused-but-set-variable` and
  `-Wno-error=strict-prototypes`.
- Baseline: the 18 files that the backports touch compiled without errors before
  any change. Afterwards, all changed files compiled without errors or warnings,
  as did those enabled by the new options (JIT, XDP, vsock, vhost, crypto,
  veth, dummy, dm-snapshot, usermode helper) and the folders `kernel/bpf/`, SELinux,
  `drivers/xiaomi/` and `drivers/gpu/trace/`. Symbols checked with `llvm-nm` (the
  tables point to the new functions, defined where they are used).
- Reproducibility: patches `0001`–`0011` applied with `git am` on top of the base
  produce a tree identical (`fe0860a94118…`) to the working one.
- Limits: the final kernel link, the `Image`, the `boot.img` and the device test
  were not done. The Mali folder has Samsung code that clang 21
  rejects (`gpexbe_qos_internal.h`, `implicit-int`); with the final compiler, this
  must be reassessed.

## Update of 14/11/2026

Legacy KernelSU-Next was integrated (manual hooks, always enabled), and the tree
received CIP 4.19.325-cip137 and started compiling with the system clang. Details,
the build status and the disabled protections: `docs/kernel-cip.md` and
`docs/kernel-samsung-security.md`.
