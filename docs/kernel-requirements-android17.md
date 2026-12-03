# Kernel requirements for Android 17 on the S20+ (SM-G986B)

Survey of 13/11/2026, done on the current AOSP code (`main` branch), on the
extracted HyperOS 17 (`nezha OS4.0.5.0.XPACNXM`), on the S20+ factory kernel
(Linux 4.19.87, configuration embedded in the `boot.img` of firmware
`G986BXXSNHYB1`) and on the notes of the user's UN1CA fork
(`At30c/ShitStockModOrSomething`), which already runs Android 17 on Exynos 990.
Nothing here was tested on the device; it is the basis for the `kernel` stage.

## Summary

| Requirement | Severity on 4.19 | Evidence |
|---|---|---|
| Capabilities 38 to 40 (`CAP_PERFMON`, `CAP_BPF`, `CAP_CHECKPOINT_RESTORE`) | **Fatal** for `zygote_next` processes | Android 17 Rust zygote; fork patch `0003` |
| Minimum kernel 5.4 in the BPF loader | **Fatal**: reboots with `bpfloader-failed` | `NetBpfLoad.cpp`; fork notes |
| Modern BPF features (ringbuf, BTF, bounded loops etc.) | **Fatal**, even after getting past the version lock | fork notes; patches `0004` to `0009` and `0013` |
| Vendor compatibility level (FCM) = 4 | Outside what Android 17 supports | vendor `manifest.xml`; AOSP matrices |
| 15 divergences from the official 4.19 configuration | Required by the matrix; vary | `kernel/configs` `s/android-4.19` |
| `CONFIG_NET_ACT_BPF` | Required by the 202504 matrix | fork notes |
| binderfs | Required (`ANDROID_BINDERFS`) | `init.rc` |
| `memory_recursiveprot` in cgroup v2 | To be confirmed on the device | `libprocessgroup`; patch `0001` |
| `close_range` | Recommended (slow without it) | `bionic` `spawn.cpp`; patch `0008` |
| `cgroup.kill` | Recommended (has an alternative) | `processgroup.cpp`; patch `0002` |
| EROFS with `lz4_0padding` | Needed to mount HyperOS images without regenerating them | `dump.erofs` on the images |

## 1. Capabilities 38 to 40 (the "41 capabilities")

- Android is built with `CAP_LAST_CAP == CAP_CHECKPOINT_RESTORE` (40), i.e.
  41 capabilities (0 to 40). `init` has
  `static_assert(CAP_LAST_CAP == CAP_CHECKPOINT_RESTORE)`
  ([capabilities.cpp](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/capabilities.cpp)).
- The 4.19 kernel only knows up to `CAP_AUDIT_READ` (37). The last three arrived in
  Linux 5.8 and 5.9.
- **`init` itself tolerates this:** `ComputeLastValidCap` discovers at run
  time the last accepted capability and only removes those from the bounding set.
- **The `.rc` parser rejects services** that request a capability above the last
  accepted one: `capability '…' not supported by the kernel`
  ([service_parser.cpp](https://android.googlesource.com/platform/system/core/+/refs/heads/main/init/service_parser.cpp)).
  Today no checked AOSP `.rc` (init, perfetto, simpleperf, gpuservice) nor any
  from the extracted HyperOS 17 requests `PERFMON`, `BPF` or `CHECKPOINT_RESTORE`, and no
  HyperOS file has those bits in `fs_config`.
- **The real problem is the new zygote, in Rust:** HyperOS 17 ships
  `system/bin/zygote_next` (with `zygote_next.rc`) and Rust libraries
  (`libzygote.dylib.so` and others). According to the fork's patch `0003`, when specializing
  a child process it reads and drops each capability up to 40; on 4.19,
  `PR_CAPBSET_READ(CAP_PERFMON)` returns `EINVAL`, zygote treats it as fatal and
  aborts all `NativeOnlySandboxedProcessService`.
- **Fix (fork patch `0003`):** declare capabilities 38 to 40 in
  `include/uapi/linux/capability.h` and the corresponding names of the SELinux
  `capability2` class in `security/selinux/include/classmap.h`. 4.19 already stores the
  sets in 64 bits, so recognizing the numbers is enough for `PR_CAPBSET_READ`
  and `PR_CAPBSET_DROP`; it does not port the perf, BPF or checkpoint subsystems.

## 2. BPF loader (`netbpfload`)

- [NetBpfLoad.cpp](https://android.googlesource.com/platform/packages/modules/Connectivity/+/refs/heads/main/bpf/loader/NetBpfLoad.cpp)
  raises the minimum kernel each version and returns an error if it is not met:
  Android 12/13 require 4.9; 14, 4.14; 15, 4.19; **25Q2 (Android 16) onward,
  5.4** (`"Android 25Q2 requires kernel 5.4."`). It also requires a 64-bit kernel
  from 25Q2 and warns when the kernel is not LTS.
- The `bpfloader` service has `reboot_on_failure`: the failure reboots the device with the
  reason `bpfloader-failed` (observed in the fork notes).
- The fork solved it on two fronts: in the system, it disabled the 5.4/5.10 locks in
  `netbpfload` and in `libnetd_updatable`, extended the metadata of two 4.19
  programs in `netd.o` up to API 37 and removed two optional BPF consumers from
  service-connectivity; in the kernel, it applied the BPF patches (`0004` ringbuf in
  helper arguments, `0005` modern BTF types, `0006` pseudo map value,
  `0007` bounded loops, `0009` new program load attributes, `0013`
  map flags, freeze and global data). Just getting past the version lock is not enough:
  the old kernel rejected part of the ABI of the BPF objects.

## 3. Vendor compatibility level (FCM)

- The S20+ vendor declares `target-level="4"` (Android 10) in
  `vendor/etc/vintf/manifest.xml`.
- Android 17 ships matrices for levels 5, 6, 7, 8, 202404, 202504 and 202604
  ([compatibility_matrices](https://android.googlesource.com/platform/hardware/interfaces/+/refs/heads/main/compatibility_matrices/));
  level 5 is deprecated and only exists to keep the requirements of the
  `android11-5.4` kernel. **Level 4 no longer exists.**
- Pending: check how the fork handles this (probably by adjusting the manifest's
  `target-level`) and the real impact on boot.

## 4. Official 4.19 kernel configuration

- The 4.19 requirements only exist for Android 12
  ([`s/android-4.19`](https://android.googlesource.com/kernel/configs/+/refs/heads/main/s/android-4.19/)),
  used by the level 6 matrix. From Android 13 on there are no requirements for
  4.19; Android 17 (`c/`) only has requirements for 6.12, for devices launched
  with it. In [kernel-lifetimes.xml](https://android.googlesource.com/kernel/configs/+/refs/heads/main/kernel-lifetimes.xml),
  `android-4.19` (non-GKI) reached end of support on 01/01/2025.
- Comparison between `android-base.config` (259 lines) and the factory kernel
  configuration (6,664 lines): **15 divergences**.
  - Required and absent or disabled: `ANDROID_BINDERFS`, `BPF_JIT`,
    `FS_VERITY`, `FS_VERITY_BUILTIN_SIGNATURES`, `TRACE_GPU_MEM`,
    `STATIC_USERMODEHELPER`, `DM_SNAPSHOT`, `VETH`, `DUMMY`, `XFRM_MIGRATE`,
    `CRYPTO_CHACHA20POLY1305` and `CRYPTO_XCBC`.
  - Should be disabled and are enabled: `IP6_NF_NAT`, `PM_AUTOSLEEP` and
    `RT_GROUP_SCHED`.
  - Some may not exist as options in the factory 4.19 (`ANDROID_BINDERFS`,
    `FS_VERITY`, `TRACE_GPU_MEM` appear as absent); confirm in the source code.
- Still to compare: `android-base-conditional.xml` and the
  `android-recommended*.config` files.
- `CONFIG_NET_ACT_BPF` (disabled in the factory one) is not on the 4.19 list, but
  is required by the 202504 matrix, according to the fork notes.

## 5. Other features used by Android 17

- **binderfs:** `init.rc` mounts `binder` at `/dev/binderfs` and creates
  `/dev/binder`, `/dev/hwbinder` and `/dev/vndbinder` as links
  ([init.rc](https://android.googlesource.com/platform/system/core/+/refs/heads/main/rootdir/init.rc)).
- **cgroup v2:** `libprocessgroup` mounts with `memory_recursiveprot`
  (`cgroup_map_write.cpp`) and uses `cgroup.kill` when it exists
  (`CgroupKillAvailable` in `processgroup.cpp`, with an alternative). The fork's patches
  `0001` and `0002` handle both.
- **close_range:** bionic's `posix_spawn` tries
  `close_range(3, ~0U, CLOSE_RANGE_CLOEXEC)` (5.11+ or ACK 5.10); without it, it marks
  descriptor by descriptor up to `RLIMIT_NOFILE`, which is slow
  ([spawn.cpp](https://android.googlesource.com/platform/bionic/+/refs/heads/main/libc/bionic/spawn.cpp)).
  Fork patch `0008`.
- **From the fork, still without evidence gathered in AOSP:** `vsock` for perfetto
  (`0010`), `MADV_COLD`, `MADV_PAGEOUT` and `process_madvise` (`0014`), position of
  `nr_indirectly_reclaimable` in vmstat (`0022`).

## 6. EROFS

- HyperOS images use EROFS with lz4 and the incompatible feature
  `lz4_0padding` (`dump.erofs -s`).
- The factory kernel has no EROFS. ExtremeKRNL has `fs/erofs` ported (only
  disabled); Samsung's official code needs to be checked when it arrives.
  Alternative: generate the port images with compatible EROFS options.

## Next steps

1. With Samsung's official source code: check which options exist, apply
   the configuration fragment (items from section 4, `NET_ACT_BPF`, KernelSU-Next) and
   evaluate EROFS.
2. Decide with the user which fork patches to apply; those of sections 1 and 2 are
   needed for Android 17 to boot.
3. Investigate handling of the vendor's FCM 4 (section 3).

## 7. Analysis of the Android 17 (HyperOS) BPF programs

Done on 13/11/2026 on the 22 BPF objects extracted from HyperOS 17: connectivity
module (`com.android.tethering`: `netd.o`, `offload.o`, `clatd.o`,
`dscpPolicy.o`, `osrtpPolicy.o`), `uprobestats` and platform
(`system/etc/bpf`). Raw result in `out/analysis/bpf/hyperos/analise-bpf.tsv`.

**New format.** The HyperOS module is newer than public AOSP: it uses the
sections `.android_progs` (180-byte records) and `.android_maps` (192 bytes),
instead of `progs` and `maps`. Format deduced from the data: program = type,
attach type, uid, gid, `min_kver`, `max_kver`, flags (optional), minimum and
maximum loader version; map = type, key, value, entries, flags, uid, gid,
mode, minimum and maximum loader version, `min_kver`, `max_kver`. Loader versions
in hundredths of the API: Android 17's is 3700.

**HyperOS `netbpfload` locks** (in the binary, not in the kernel):
`Android 25Q2 requires kernel 5.4.`, `Android 25Q4 requires kernel 5.10.` and
`Android 26Q4 requires kernel 5.15.`. Android 17 is later than 25Q4, so the
loader requires 5.10. **No backport solves this**; the locks must be disabled
in the port's `netbpfload`, as the fork did. Faking a higher kernel version
would make the loader choose the 5.10 variants (with `RINGBUF`).

**Simulation of the Android 17 loader (3700) on a 4.19.87 kernel:**

- Load: `clatd` (3 functions), `offload` (8 functions, with `DEVMAP_HASH`
  replaced by `HASH` by the loader itself below 5.4), `osrtpPolicy`, and in
  `netd` bind4/6, connect4/6, sendmsg4/6, recvmsg4/6, `inet_create`,
  `ingress_account` and the four `xt_bpf` filters. All helper functions
  called go up to 51, within the 84 of 4.19.
- **Missing because of the loader:** `ingress/stats` and `egress/stats`. The
  4.19 variant exists, but only applies to loaders 3300 to 3600 (up to
  Android 16). Fix in the port: extend the maximum version in the `netd.o`
  metadata, as the fork did. These are the per-app traffic statistics.
- **No variant for 4.19:** `dscpPolicy` (QoS), `inet_release`,
  `getsockopt`/`setsockopt` and `accecn`. Check whether the system tolerates their absence
  (the fork removed two optional BPF consumers from service-connectivity).
- Maps left out on 4.19 (three `RINGBUF` and `sk_storage`, all 5.10+)
  are not used by any program that loads.

**Kernel requirements resulting from the analysis:**

| Requirement | Why | Solution |
|---|---|---|
| Attach types `BPF_CGROUP_UDP4_RECVMSG`/`UDP6_RECVMSG` (19 and 20) | `recvmsg4/6$4_19_v` are not optional; Linux 4.19 does not have these attach types (they came in 5.2) | **Already present** in Samsung's tree (backport from the Android common kernel; see `docs/kernel-backports.md`) |
| BPF JIT | The 25Q2+ loader fails with `-ENOTSUP` without JIT; it writes to `bpf_jit_enable` | `CONFIG_BPF_JIT=y` (disabled from the factory) |
| tc BPF action | `schedact/ingress_account` | `CONFIG_NET_ACT_BPF=y` (disabled from the factory) |
| `XSKMAP` | Xiaomi's `osrtpPolicy.o`, not optional | `CONFIG_XDP_SOCKETS=y` or remove the object in the port |
| Modern BTF types | Public AOSP only loads BTF from 5.10 on, but the fork needed patch `0005` | Confirm with the port's loader; basis: fork patch `0005` |

Already enabled from the factory: `BPF_SYSCALL`, `CGROUP_BPF`, `NET_CLS_BPF`,
`NETFILTER_XT_MATCH_BPF`, `NET_SCH_INGRESS`, `NET_CLS_ACT`, `KPROBES` and
`KPROBE_EVENTS`.

## 8. Backport plan

The Linux originals are in `patches/kernel/upstream/` (see its `README.md`) and
the configuration fragment in `configs/kernel/hyos990.config`.

1. Capabilities 38 to 40: `980737282232`, `a17b53c4a4b5` and `124ea650d307`. All three
   only change `capability.h` (kernel and uapi) and the SELinux class table.
2. `recvmsg4/6`: `983695fa6765` (bpf-cgroup, uapi, syscall, verifier,
   `filter.c`, IPv4 and IPv6 `udp.c`). **Correction of 14/11/2026: it already exists in Samsung's official
   tree, no backport was needed.** The result of the backports is in
   `docs/kernel-backports.md`.
3. Configuration: fragment with JIT, `act_bpf`, `XDP_SOCKETS`, the 15 official 4.19
   items and KernelSU-Next.
4. To be evaluated with the source code: modern BTF and the fork's other BPF patches
   (`0004` to `0009` and `0013`), binderfs, fs-verity and `TRACE_GPU_MEM`, which do not
   exist in the factory kernel.
5. In the port, outside the kernel: disable the `netbpfload` version locks and
   extend the 4.19 variants of `ingress/stats` and `egress/stats` in `netd.o`.
   **Done on 15/11/2026** in the module `platforms/exynos990/port/system/BPF on kernel 4.19` (also the lock in
   `libnetd_updatable.so` and the ringbuf consumers of `service-connectivity.jar`);
   see `docs/bpf-kernel-419.md`. Not tested on the device.
