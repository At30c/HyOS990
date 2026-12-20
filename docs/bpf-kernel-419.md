# Android 17 BPF on kernel 4.19

Check from 15/11/2026, on HyperOS OS4.0.5.0.XPACNXM (nezha, Android 17), and the module
`platforms/exynos990/port/system/BPF on kernel 4.19`, which disables the locks found. Explicit base: the
`tethering_legacy` module of the fork `At30c/ShitStockModOrSomething` (author Ats0c_, fork of
UN1CA, GPL-3.0-or-later), written for One UI 9. Its byte patterns are tied to the SHA-256 of
the Samsung binaries and do not fit HyperOS, so they were surveyed again. **Not tested on
the device.**

## Where the locks are

Search for kernel version messages in all binaries, libraries, jars and APEXes of the HyperOS
partitions (including the payload of each APEX; the three with EROFS were extracted with
`fsck.erofs`). There are locks only in the APEX `com.android.tethering` (connectivity
module):

| File | Lock | On 4.19 |
|---|---|---|
| `bin/netbpfload` | kernel < 4.9; U requires 4.14; V requires 4.19 | passes |
| `bin/netbpfload` | **25Q2 requires 5.4**, **25Q4 requires 5.10**, 26Q4 requires 5.15 | **fatal** (`reboot_on_failure reboot,bpfloader-failed`) |
| `bin/netbpfload` | minimum sublevel of each LTS, "only supports LTS kernels", "Unsupported kernel version" | only a log warning; 4.19.325 exceeds the minimum (4.19.236) |
| `lib64/libnetd_updatable.so` | **25Q2 requires 5.4** (at netd initialization) | **fatal** (`netd` aborts) |
| `lib64/libnetd_updatable.so` | 4.9, U 4.14, V 4.19 | passes |
| `etc/bpf/mainline/netd.o` and `netd@funcs.o` | `ingress_stats_4_19_t` and `egress_stats_4_19_t` limited to API 3600 (Android 16) | **fatal**: without them netd aborts (pinned programs missing) |
| `javalib/service-connectivity.jar` | `LocalNetEventListener` and the loopback consumer use 5.10+ ringbufs that the loader skips on 4.19 | **fatal**: `SIGABRT` in `system_server` (observed in the fork) |

Maps left out on 4.19: `sk_storage`, `packet_trace_ringbuf`, `local_net_note_op_ringbuf` and
`loopback_access_ringbuf` (all 5.10+). The last two are the consumers above;
`packet_trace_ringbuf` is only used on demand by tracing (perfetto).

Outside the connectivity module: `/system/bin/bpfloader` (the platform loader, in Rust with
libbpf, run by `netbpfload` in the same process) has no version lock. Its objects that use
ringbuf, iterators or kernel BTF (`timeInState`, `taskRename`, `bpfMemEvents`, `dmabufIter`
etc.) do not load on 4.19; in the fork, with the same AOSP loader on One UI 9 and kernel
4.19, this did not prevent boot. **Still to confirm on the device** (reboot reason
`bpfloader-failed`).

On the kernel side, the options requested by the 13/11 analysis are in the built kernel:
`BPF_SYSCALL`, `CGROUP_BPF`, `BPF_JIT` (and `JIT_ALWAYS_ON`), `NET_CLS_BPF`, `NET_ACT_BPF`,
`NETFILTER_XT_MATCH_BPF`, `XDP_SOCKETS` (required by Xiaomi's `osrtpPolicy.o`) and
`BPF_EVENTS`; the `recvmsg4/6` hooks already existed in the Samsung tree.

## Fixes (OS4.0.5.0 addresses)

Each lock is a `tbz wN, #0, <continuation>` on the platform version flag, right after
comparing the kernel version. It becomes `b <continuation>`: the error is never reached and
the real kernel version still selects the 4.19 variants of the programs (faking a higher
version would select the 5.10 variants, with ringbuf).

| File | Address | Before | After |
|---|---|---|---|
| `netbpfload` | `0xc0a4` | `tbz w11, #0, 0xc0c8` (25Q2) | `b 0xc0c8` |
| `netbpfload` | `0xc0d8` | `tbz w10, #0, 0xc0f0` (25Q4) | `b 0xc0f0` |
| `netbpfload` | `0xc100` | `tbz w8, #0, 0xc124` (26Q4) | `b 0xc124` |
| `libnetd_updatable.so` | `0x91c4` | `tbz w8, #0, 0x9294` (25Q2) | `b 0x9294` |
| `netd.o`, `netd@funcs.o` | records 11 and 20 of `.android_progs` | max API 3600 | 65536 |

In the jar, by pattern (the method signature changed relative to One UI 9):
`getLocalNetEventListener(...)` returns `null` (`ConnectivityService` already checks for
`null` before its only use) and the call to `nativeInitLoopbackEventConsumer()` becomes a
`goto` to the continuation.

`compile.sh` requires each pattern to appear exactly the expected number of times (1 or 2)
and checks after writing; another HyperOS version with different patterns stops the stage
with a clear message, instead of corrupting the binary.

## Building the APEX

1. `original_apex` from the extraction's `com.android.tethering.capex`; payload separated
   from the AVB footer (`avbroot avb unpack`).
2. Binaries edited in place inside the ext4 image: the physical block of each section comes
   from `debugfs`'s `bmap`, and the original content is checked before writing (owner, mode
   and xattrs stay intact).
3. Jar: `apktool d`, edits, `apktool b --copy-original`, `sign_apk.sh align`, same class count
   (`dex_info.sh`); swapped into the payload with `debugfs` with the original owner
   (1000:1000), mode and SELinux label, growing the image with `resize2fs` when space is
   lacking (there were 7 free blocks). `e2fsck` checks the image.
4. AVB footer with the project's AVB key (`scripts/avb.sh sign IMAGE "" TEMPLATE`: hash tree
   without FEC, property `apex.key`, algorithm `Sha256Rsa4096`), and `apex_pubkey` with the
   same key. Checked: signature trusted by the key, valid tree and data equal to the edited
   data.
5. Container: `apex_payload.img` and `apex_pubkey` uncompressed, `zipalign` of 4096 and v1 to
   v3 signature with the project platform key (`scripts/sign_apk.sh`, new APEX type;
   `--alignment-preserved`, otherwise apksigner realigns to 4 bytes).
6. Installed as `system/apex/com.android.tethering.apex` (uncompressed; apexd accepts `.apex`
   in place of `.capex`). `remove.txt` deletes the `.capex` and the six dexpreopt artifacts of
   the original `service-connectivity.jar`.

apexd trusts a pre-installed APEX by the key it carries itself (`apex_pubkey`), so changing
the payload key is accepted on the system partition.

## Checks

- Isolated test of `compile.sh` and a real run of `./build.sh --from patches --to apps`
  (code 0): 38 MB APEX in `out/port/y2s/fs/system/system/apex/`, `.capex` and `oat` removed,
  `fs_config` with `0644`, context inherited from `/system/apex`.
- Independent check of the generated APEX: 4096-aligned, container signed only with the
  project key, `apex_pubkey` equal to the project's AVB key, trusted AVB signature, valid
  hash tree, sound ext4; difference from the original payload only in the five edited files;
  the four instructions disassembled again are the expected branches (`b 0xc0c8`,
  `b 0xc0f0`, `b 0xc124`, `b 0x9294`); 6 bytes changed in each `netd*.o`; jar with 2092
  classes (DEX 039), original owner, mode and label and both edits present.
- Bug found and fixed in the test: the mode of the swapped jar came out `0664` (wrong mode
  composition in the `debugfs` command); `compile.sh` now checks owner, mode and label after
  the swap.
- The five test suites passed.

## Pending items

- Test on the device: boot without `bpfloader-failed`/`netbpfload-failed`, `netd` not
  aborting, `system_server` without `SIGABRT`, network and tethering working; check the
  platform `bpfloader`.
- Whether the kernel actually accepts each program (4.19 verifier with the Android 17
  objects): in the fork, with the Exynos 990 4.19 kernel, the legacy maps and programs
  loaded; here it can only be confirmed on the device (`dmesg`/`logcat -s NetBpfLoad`).
- `packet_trace_ringbuf` (on-demand packet tracing) and `libmemevents` (memory ringbuf, not
  fatal in the fork) remain unsupported.

## Map of the locks for any kernel (20/12/2026)

`perl scripts/bpf_locks.pl EXTRACTION KERNEL` lists, for a HyperOS extraction and a kernel version, which locks block, the
exact bytes to edit, and the programs and maps without a variant for that kernel. Run on nezha OS4.0.5.0 and mist
OS4.0.7.0: `netbpfload` is the same file in both, and every pattern below is found the expected number of times in both.

| File | Lock | Needs | Address | Before → after |
|---|---|---|---|---|
| `netbpfload` | Android V | 4.19 | `0xc06c` | `cbz w9, 0xc090` → `b 0xc090` |
| `netbpfload` | 25Q2 | 5.4 | `0xc0a4` | `tbz w11, #0, 0xc0c8` → `b 0xc0c8` |
| `netbpfload` | 25Q4 | 5.10 | `0xc0d8` | `tbz w10, #0, 0xc0f0` → `b 0xc0f0` |
| `netbpfload` | 26Q4 (flag off on Android 17) | 5.15 | `0xc100` | `tbz w8, #0, 0xc124` → `b 0xc124` |
| `libnetd_updatable.so` | Android V | 4.19 | `0x9084` | `tbz w8, #0, 0x91b0` → `b 0x91b0` |
| `libnetd_updatable.so` | 25Q2 | 5.4 | `0x91c4` | `tbz w8, #0, 0x9294` → `b 0x9294` |
| `netd.o`, `netd@funcs.o` | `*gress_stats_4_19_t` | 4.19 | two records | maximum API 3600 → 65536 |
| `netd.o`, `netd@funcs.o` | `*gress_stats_4_9_t` (a kernel below 4.19) | 4.9 | two records | maximum API 3500 → 65536 |

The two Android V locks only matter on a kernel 4.14 and are not in the module yet.

**The LineageOS kernels make the edits unnecessary.** `newuname()` in `kernel/sys.c` answers another release to the
processes `netbpfload`, `bpfloader` and `netd`: `5.10.200` on universal9830 (`CONFIG_FAKE_UNAME_5_10`) and `5.10.239` on
universal9611 (root only), and both trees carry the BPF features behind it (ring buffer, socket storage,
get/setsockopt hooks). With 5.10 every lock that is on passes, and only the 6.1 AccECN programs and the 5.15 DSCP
program of netd have no variant. Consequences:

- Exynos 9611 starts **without** this module. If the boot stops in `bpfloader-failed` or `netd`, the table above is ready.
- On the Exynos 990 the module dates from the ExtremeKRNL kernel and is probably not needed since the LineageOS one (27/11/2026).
  To verify on the phone before removing it: the pinned programs in `/sys/fs/bpf/netd_shared`, and a boot without the module.
