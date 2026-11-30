# Xiaomi kernel interfaces used by HyperOS

Survey of 14/11/2026, based on the user's pointer to Xiaomi's official kernel
repository. Nothing has been copied or ported yet.

## Xiaomi repository

- `github.com/MiCode/Xiaomi_Kernel_OpenSource`, one branch per device and Android
  version (268 branches). The letters follow the Android versions without skipping any:
  `u` (14), `v` (15), **`w` (16)**. In other words, **"Android W" is Android 16**
  (HyperOS 3), not 17.
- Family 17: **`popsicle-w-oss`**, "Xiaomi 17, Xiaomi 17 Pro AND Xiaomi 17 Pro
  Max for Android W" (09/03/2026). **There is no branch for the 17 Ultra (nezha)**, the donor,
  nor an Android 17 branch for the family.
- The branch carries the vendor part (Qualcomm and Xiaomi kernel modules on top of
  GKI 6.12), with its own folder `drivers/xiaomi/`: `hypsys_netlink`,
  `mi_kernel_monitor`, `mi_trace`, `mi_ubt`, `mi_stack`, `bootmonitor`,
  `boottime`, `memcheck`, `swinfo`, `mtdoops`, `printk_enhance`,
  `dump_display`, plus `drivers/input/fingerprint/mi_fp`.

## What HyperOS 17 (nezha) uses

Search for references in the system, system_ext and product of the extracted HyperOS:

| Interface | Users in HyperOS 17 | Code in `popsicle` |
|---|---|---|
| hypsys | `hypsys_system`, `xiaomi.system.hypsys.common-V2-java`, `miui-services.jar` | **Yes** (`drivers/xiaomi/hypsys_netlink`) |
| millet (app freezing) | `services.jar`, `miui-services.jar`, `millet_monitor`, `libmiui_service.so` | **Not published** |
| migt (scheduling for games and performance) | `miui-framework.jar`, `miui-services.jar` | **Not published** |
| `/proc/mi_*`, `/sys/kernel/mi_*` | `miui-services`, `hypsys_system`, `libmiperfturbo.so`, `miui-cameraopt.jar` | To be mapped |
| bootmonitor | `miui-services.jar`, `hypsys_system` | Yes (`drivers/xiaomi/bootmonitor`) |
| `mi_kernel_monitor`, `mi_ubt`, `swinfo` | None | Yes (diagnostics only) |

## `hypsys_netlink`

- 341 lines (`.c` and `.h`), GPL-2.0+, Copyright Xiaomi 2024; option
  `CONFIG_MI_HYPSYS_NETLINK`.
- Creates a kernel netlink socket on `NETLINK_USERSOCK` and exports
  `hypsys_event_alloc`, `hypsys_event_add_int`, `hypsys_event_add_str`,
  `hypsys_event_report` and `hypsys_event_destroy`, so that other Xiaomi drivers
  can send events to `hypsys_system`.
- Uses only APIs present in 4.19 (netlink, workqueue, mutex, `proc_fs`), without
  GKI-exclusive hooks. No Samsung driver creates a kernel socket on
  `NETLINK_USERSOCK` (checked in the unified tree). **Backport feasible.** Without
  event-producing drivers, the channel exists but stays empty.

## millet and Samsung's freecess

- `millet` is not published. The S20+ kernel has Samsung's equivalent,
  **freecess** (`CONFIG_SAMSUNG_FREECESS=y`, `drivers/staging/android/freecess*.c`,
  `NETLINK_KFREECESS` = 27), with hooks in `drivers/android/binder.c`,
  `binder_alloc.c`, `kernel/signal.c` and `kernel/cgroup/freezer.c`: the same
  points that millet uses.
- Possible path: implement the interface that HyperOS expects from millet on top of
  the freecess hooks. The protocol would need to be deduced from the system side
  (`millet_monitor`, `services.jar`, `miui-services.jar`, `libmiui_service.so`).

## Possible next steps

1. Port `hypsys_netlink` to the unified tree (user decision).
2. Map the `/proc/mi_*` and `/sys/kernel/mi_*` paths used by HyperOS 17.
3. Study the millet and migt protocol from the HyperOS system.

## Kernel logs: Xiaomi and ExtremeKRNL — 15/11/2026

Read-only comparison, without backport, build or flash. The Xiaomi
reference is the public branch `popsicle-w-oss`; the consulted index does not list a
nezha branch. Therefore it allows studying the published mechanisms of the family,
but does not prove that the code is identical to the Android 17 donor kernel.
The local reference is `out/kernel/extremekrnl/` and the effective configuration is in
`out/kernel/out/y2slte/config`.

**Conclusion: the basic log interface is common; the extensions and persistence
are not the same.** The lack of the Xiaomi modules does not, by itself, prevent init from
writing to `/dev/kmsg`.

| Layer | Published Xiaomi | S20+ ExtremeKRNL |
|---|---|---|
| Kernel and init messages | Uses the common Linux log; the collectors call `kmsg_dump_get_buffer` | `CONFIG_PRINTK=y`, 2 MiB buffer (`CONFIG_LOG_BUF_SHIFT=21`), kmsg interfaces |
| Persistence in RAM | `qcom_dynamic_ramoops.c` creates a ramoops device from memory reserved in the DT | `CONFIG_PSTORE=y`, `CONFIG_PSTORE_RAM=y`, `CONFIG_PSTORE_CONSOLE=y`, `CONFIG_PSTORE_PMSG=y`; `debug-snapshot-pstore.c` registers ramoops over `log_pstore` |
| Diagnostic prefixes | `printk_enhance` adds context, PID and CPU through Android printk hooks | `CONFIG_PRINTK_TIME=y` and `CONFIG_PRINTK_PROCESS=y`; Samsung implementation, without binary equivalence with the Xiaomi module |
| Own collection | Xiaomi `mtdoops` and `bootmonitor` | Samsung `sec_debug`, `sec_log`, `last_kmsg`, `first_kmsg`, `debug-snapshot` |

### Xiaomi extensions and evidence in the donor

- The published `drivers/xiaomi/mtdoops/mtdoops.c` reads kmsg and pmsg, writes to a
  block device given by the `devname` parameter and records reboot and
  button events. The user interface uses the name `mtd0`.
  **It is not the same driver** as `drivers/mtd/mtdoops.c` present in the local kernel.
  In that published branch, the dump call inside the panic callback is
  commented out; persistence of every panic cannot be promised by this module.
- `drivers/xiaomi/bootmonitor/` keeps events and data in its own storage
  and creates `/proc/boot_monitor`. This is different from the timeout monitor built
  into the init executable, analyzed in `rescueparty-fastboot.md`.
- The extracted nezha firmware contains `qcom_dynamic_ramoops.ko`, `mtdoops.ko` and
  `printk_enhance.ko`, listed in `vendor_dlkm/lib/modules/modules.load`.
  The script `system_ext/bin/mtdoopslog.sh` reads `/dev/mtd0` into
  `/data/local/log/mtdoops.md`; its service is disabled by default and depends
  on being triggered. This confirms the donor's expectations, not execution on the port.
- The donor's Qualcomm/Xiaomi binary modules are not interchangeable with
  the Samsung 4.19 kernel. They were not loaded or copied into it in this analysis.
  The extracted `mtdoops.ko` declares
  `vermagic=6.12.69-android16-6-4k SMP preempt mod_unload modversions aarch64`.

### Why collection through recovery may not show the previous boot

1. `drivers/samsung/debug/sec_debug_first2M_log.c` zeroes its area with `memset`
   in `secdbg_f2mk_init` and registers the early-log hook. Thus,
   `first_kmsg` may show the start of recovery itself, as in the real collection.
2. `sec_debug_last_kmsg.c` tries to copy the previous content of the Samsung buffer;
   preservation depends on the content and state of that area between boots.
   The available collection brought the bootloader, without the HyperOS failure.
3. The local pstore has a `log_pstore` area of **32 KiB**, defined in
   `include/dt-bindings/soc/samsung/debug-snapshot-def.h` and in the Exynos DT.
   `debug-snapshot-pstore.c` splits the area between record and pmsg; it does not assign
   space to `console_size`. Enabling `CONFIG_PSTORE_CONSOLE` alone does not
   guarantee a `console-ramoops` file in this arrangement.
4. The real recovery dmesg collected in
   `out/logs/boot-20261115-recovery-manual/dmesg-recovery.txt` confirms ramoops
   registered at `0xeb308000`, size `0x8000`, but reports an invalid signature
   of the buffers (`0xffffffff`). Pstore mounted and empty does not mean the driver
   is absent; nor does it identify who invalidated or failed to write the area.

Possible next investigation: check the same memory reservation and its
preservation in the port's DTB, in the bootloader and in recovery, and evaluate a
persistent console area. No layout or logging change was implemented.
None of these findings confirms the trigger of the reboot into fastboot.

Primary sources consulted:

- [Official Xiaomi branch index](https://github.com/MiCode/Xiaomi_Kernel_OpenSource).
- [popsicle-w-oss branch](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/popsicle-w-oss).
- [Qualcomm ramoops](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/popsicle-w-oss/drivers/soc/qcom/qcom_dynamic_ramoops.c).
- [Xiaomi mtdoops](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/popsicle-w-oss/drivers/xiaomi/mtdoops/mtdoops.c).
- [Xiaomi printk_enhance](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/blob/popsicle-w-oss/drivers/xiaomi/printk_enhance/printk_enhance.c).
- [Xiaomi bootmonitor](https://github.com/MiCode/Xiaomi_Kernel_OpenSource/tree/popsicle-w-oss/drivers/xiaomi/bootmonitor).

Limitations: public code of a close family and local files, without a provoked
persistence test on the device. Reading the two `haotian_*`
fragments through the connector failed; they were not used to state Xiaomi's effective
configuration. The Samsung options were checked in the compiled configuration.

## 21/11/2026: `thermal_message` implemented (patch `0015`)

HyperOS reads `/sys/class/thermal/thermal_message/board_sensor_temp` and
`ambient_sensor_temp` in thousandths of a degree (MIRIM's `ThermalResourceMonitor`,
`SceneContextCollector.readBackShellTemp`/`isHwFreqThrottled` and `PowerInsight`;
`SceneContextCollector` divides by 1000, and `ThermalResourceMonitor` reads an integer). In
`popsicle-w-oss` the interface does not appear. It is in `drivers/thermal/thermal_core.c` in
Xiaomi's 4.19 branches, such as `alioth-r-oss` and `umi-q-oss`: a `thermal_message` device in
`thermal_class`, with `sconfig`, `boost`, `temp_state`, `cpu_limits`, `board_sensor`,
`board_sensor_temp`, `ambient_sensor`, `ambient_sensor_temp` and `screen_state`.

In those kernels, the temperatures are only storage written by `mi_thermald`. The patch
`patches/kernel/hyos990-cip/0010-thermal-message-xiaomi.patch` (own kernel, CIP) keeps the nodes and the
permissions, but reads the Samsung thermal zones while nobody writes: `battery` for the
casing and `ac` for ambient (with `battery` as fallback). Writes still take effect.
`cpu_limits` accepts and ignores (the Xiaomi function depends on Qualcomm), and `screen_state` was
left out (Xiaomi DRM notifier). The `sysfs_thermal` label of `/devices/virtual/thermal`
already covers the node, and `system_server` already has read access. Device validation pending.

The nezha DTBO (extracted from the Fastboot package, `out/analysis/nezha-dtb/`) declares
`thermal-message { board-sensor = "VIRTUAL-SENSOR0"; }`, without `ambient-sensor`.
`VIRTUAL-SENSOR0` does not exist in the DT: it is a virtual sensor of `mi_thermald`, which
confirms that the kernel only exposes the node. The same DTBO lists the nezha Xiaomi drivers
(`xiaomi-touch`, `xiaomi,xiaomi-fp`, `xiaomi,mi_trace`, `xiaomi,millm`,
`xiaomi,smart_charge`, `xiaomi_rsmc`, `xiaomi,mitee`, `xiaomi,strategy_fg` etc.),
a reference for the Xiaomi interfaces plan in our own kernel.
