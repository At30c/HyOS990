# Millet (HyperOS app freezer) on the Exynos 990 LineageOS kernel

Date: 27/11/2026. State: built, **not tested on the device**. Exynos 9611 (4.14) port: section at the end.

## Why

On the CN region HyperOS turns the Google cached-app freezer off on purpose
(`CachedAppOptimizer.updateUseFreezer`: `persist.sys.powmillet.enable=true` and
`ro.miui.region=CN` → `Freezer disabled`) and freezes background apps with its own
`GreezeManagerService` (miui-services.jar). Greeze freezes through the cgroup v2 freezer
(`/sys/fs/cgroup/apps/uid_<uid>/cgroup.freeze`, `FreezeUtils`, "cgroup_v2_sys_app_isolation
apps") and relies on the kernel **Millet** framework to learn when a frozen app must be thawed:
a binder transaction to it, a fatal signal, incoming TCP traffic. Those events come over netlink
to `millet_monitor` (system_ext, `libmillet_comm.so`), which forwards them to Greeze.

On the boot of 27/11/2026 (`out/logs/lineage-boot-20261127T0442`) `millet_monitor` opened
NETLINK 31 (`ro.millet.netlink=31`), but on this kernel protocol 31 belongs to the Exynos HDCP
DisplayPort driver (`NETLINK_HDCP`) and to the Broadcom Wi-Fi driver (`BCM_NL_USER`), and the
first `getsockopt` was denied by SELinux. No Millet existed in the kernel.

## Protocol (checked against libmillet_comm.so of OS4.0.5.0)

`create_millet_sock_type`: `socket(AF_NETLINK, SOCK_RAW, ro.millet.netlink)`, bound to
`getpid() + type` (one socket per type). `millet_sendmsg`: `nlmsg_len` 96 (header + 80-byte
`struct millet_userconf`), owner = type, ports `0xabcddcba` → `0x12341234`.
`millet_recv_once`: 160-byte buffer (header + 144-byte `struct millet_data`), checks
`msg_type` 1..3 (1 = loopback/handshake, stores the monitor type; 2 = message for that type) and
the ports. That is exactly the layout of the Xiaomi sources published for sm8250 (version 1.0),
so the structs were kept byte for byte and their sizes are checked at build time.

## Kernel port (`patches/kernel/lineage/0013`)

Origin: Xiaomi Technologies, `drivers/mihw/millet` of the sm8250 kernel sources (GPL-2.0,
guchao1@xiaomi.com, 2019–2020), read from the public trees
`LeviMarvin/android_kernel_xiaomi_alioth` (`tenduo`) and `sakana164/kernel_xiaomi_sm8250`
(`qcom_xaga_millet`, GKI variant). Copies in `out/analysis/millet-src/`.

- `drivers/xiaomi/millet/`: core (netlink, `/proc/millet/{millet_stat,version}`), binder,
  signal, handshake and pkg (netfilter `LOCAL_IN`) subsystems. `CONFIG_MILLET=y`,
  `CONFIG_MILLET_NETLINK=29` (the original `NETLINK_MILLET`; 23–26, 28 and 29 are free here).
- No GKI vendor hooks on this kernel: `binder.c` calls the transaction and reply hooks next to the
  Samsung FREECESS reports, `binder_wait_for_work()` reports waits on a frozen system process,
  `binder_alloc.c` warns when the async space of a frozen process is about to run out,
  `do_send_sig_info()` reports SIGKILL/SIGTERM/SIGABRT/SIGQUIT to frozen tasks. The BINDER_STAT
  query walks `binder_procs` inside `binder.c`.
- "Frozen" (`millet_task_frozen`) covers the legacy freezer, the cgroup v2 freezer
  (`cgroup_task_frozen`) and tasks on the way into it (`JOBCTL_TRAP_FREEZE`); the Xiaomi code only
  looked at the legacy flags.
- Task pointers in the messages are zeroed before they leave the kernel; nothing is sent while a
  type has no monitor port (the original would unicast to port 0).

## Userspace

- `product/Millet on Exynos`: `ro.millet.netlink=29`.
- `system_ext/Millet on Exynos`: `(allow millet millet (netlink_socket (getopt setopt)))`.
- Greeze starts `millet_monitor` itself (`sys.millet.monitor=1` when `mPowerMilletEnable`).

## To check on the device

`cat /proc/millet/millet_stat` (ports registered per type, messages sent), `logcat -s
GreezeManager millet` ("Receive millet loop once, gz begin to work"), `dumpsys greezer`, and that
background apps freeze (`cat /sys/fs/cgroup/apps/uid_*/cgroup.freeze`) and thaw on a push
notification or a binder call. If something misbehaves, `persist.sys.powmillet.enable=false`
hands freezing back to the (here still unsupported) Google freezer path.

## Not done

- Binder freeze notifications (`BC_REQUEST_FREEZE_NOTIFICATION`, Linux 6.12;
  `addFrozenStateChangeCallback returned -38` in AudioFlinger): only used by the Google freezer.
- `/proc/sys/millet/freeze_pid` and `thaw_pid`: Greeze only uses them on XRING SoCs.
- `mimd` memcg (`/dev/memcg/mimd/uid_*/memory.mctrl.name`): a Xiaomi memcg extension.

## Exynos 9611 (4.14) port (27/12/2026)

`patches/kernel/lineage-universal9611/0044`, for the Galaxy M21s/F41 (LineageOS universal9611, 4.14.357). Built, **not
tested on the device**.

- The 4.14 tree already has the cgroup v2 freezer (backported: `kernel/cgroup/freezer.c`, `cgroup_task_frozen`,
  `JOBCTL_TRAP_FREEZE`), which GreezeManager freezes with, so only Millet was missing. Until this patch no M21s build had
  it: Greeze froze nothing there.
- `drivers/xiaomi/millet` and its headers come unchanged from the 4.19 port. The hooks sit at the same places of the
  4.14 code: binder reply and transaction (this binder has no FREECESS reports), `binder_wait_for_work`, the async space
  warning in `binder_alloc_new_buf_locked`, and `do_send_sig_info` after the Samsung `sig_report`.
- Netlink 29: on this kernel 27 is `NETLINK_KFREECESS`, 30 `NETLINK_LTE` (rodin's `ro.millet.netlink`) and 31
  `NETLINK_HDCP`.
- Checked: the millet objects, `binder.o`, `binder_alloc.o` and `signal.o` build with the Android Clang of the series
  and the f41 configuration (no warning; the protocol struct sizes are checked at build time); the series applies from
  the pinned commit.
- Userspace: the two modules moved to `port/` with `PLATFORMS=exynos990 exynos9611`. rodin has the same `millet_monitor`,
  `libmillet_comm.so`, `millet` domain (only create/bind/read/write on its netlink socket) and
  `persist.sys.powmillet.enable=true` as nezha.
