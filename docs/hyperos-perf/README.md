# HyperOS performance interfaces on Exynos (adaptive drivers)

Folder for the native port of the performance logic that HyperOS expects from a Qualcomm/Xiaomi
device (perf HALs and Xiaomi kernel interfaces) onto the Samsung Exynos kernels. Started on
27/11/2026 at the user's request. Only the interfaces and the behaviour are ported; no Qualcomm or
Xiaomi frequency/scheduler values are copied: the Exynos values are chosen and measured here.

Documents:

- `README.md` — this file: goal, design, target device, kernels and vendors.
- `interfaces.md` — the binder interfaces HyperOS calls (methods, from the donor proxies).
- `mapping.md` — what HyperOS asks for, when, and the Exynos action for each (to be written).
- `thread-qos.md` — the per-thread animation boost (`/dev/xr_fbt`, kernel patch `0033`).
- `memory.md` — the HyperOS lmkd, the kernel reclaim (swappiness, watermarks) and the Dalvik heap on 8 GB (S20+): the
  kill triggers set for 12-16 GB phones and the vendor swappiness 60.

## Design (decided with the user, 27/11/2026)

1. **Kernel driver `hyperos_perf`** (own code, in the HyOS990 kernel patch series): all the
   logic. It implements the Xiaomi kernel nodes HyperOS reads/writes (migt, mi_sched, ... as the
   mapping shows), receives the perf hints through its own simple interface, and translates them
   to the Exynos controls inside the kernel: EMS boost/emstune, PM QoS minimum frequencies for the
   CPU clusters, GPU and MIF, game mode. Per-device values come from the device tree, so another
   Exynos model only changes the device tree.
2. **Thin vendor HAL**: only the binder side, which a kernel driver cannot serve. It registers
   `vendor.qti.hardware.perf2.IPerf/default`, `vendor.xiaomi.hardware.uniperf.IUniperf/default`
   (and `IMiPowerHal` if needed) and forwards each hint to the driver with one write, returning
   at once (no table, no decision, no logging per hint).
3. The donor HALs are **not** reused: they are proprietary and drive Snapdragon-only kernel
   nodes (WALT, msm_performance, kgsl, bus scaling). They are read only for the interface shapes
   (descriptor, transaction codes, argument order), as done for the touch HAL
   (`docs/touchfeature-aidl.md`).

Latency budget: binder oneway 50–200 µs, table lookup < 1 µs, one write to an open node
10–50 µs, frequency change ~1 ms; a frame is 8.3 ms at 120 Hz. Today, without boosts, the Mali
governor needs ~40 ms of near-full load to start climbing.

## Target device

| Item | Value |
|---|---|
| Devices | Galaxy S20+ 5G SM-G986B (`y2s`) and S20+ LTE SM-G985F (`y2slte`, the user's device) |
| SoC | Exynos 990 (`universal9830`, `exynos9830` device tree) |
| CPU clusters | cpu0–3 Cortex-A55 442–2002 MHz; cpu4–5 Cortex-A76 507–2600 MHz; cpu6–7 Mongoose M5 546–2730 MHz (`exynos9830.dts`, `cpufreq_domain0..2`, DVFS manager `DM_CPU_CL0..2`) |
| GPU | Mali-G77 MP11, Valhall DDK r38p1 (`CONFIG_MALI_DDK_VALHALL_R38P1`); DVFS 156–800 MHz (832 MHz row present, `gpu_max_clock` 800000), governor `interactive`, `interactive_info = <377000 94 0>` (`exynos9830-mali.dtsi`) |
| GPU step-up thresholds | 260→377: 93%; 377→455: 90%; 455→572: 85%; 572→702: 90%; 702→800: 100% (`gpu_dvfs_table`, sampled every 10 ms) |
| Scheduler | Samsung EMS (`CONFIG_SCHED_EMS`, `CONFIG_SCHED_EMS_TUNE`, `kernel/sched/ems/`: emstune, boost/boost_level, ontime, frt, ecs) plus `CONFIG_SCHED_TUNE`; cpufreq governor `esgov` |
| Frequency locks | PM QoS through the Exynos DVFS manager (CPU clusters, MIF, GPU `dvfs_min_lock`), the path Samsung EPIC uses |

## Exynos controls the driver uses (kernel APIs, LineageOS 4.19 tree)

| Control | In-kernel API |
|---|---|
| CPU cluster floors/caps | PM QoS `PM_QOS_CLUSTER0..2_FREQ_MIN/MAX` (`include/linux/pm_qos.h`) |
| GPU floor/cap | PM QoS `PM_QOS_GPU_THROUGHPUT_MIN/MAX` |
| Memory (MIF) and INT floors | PM QoS `PM_QOS_BUS_THROUGHPUT`, `PM_QOS_DEVICE_THROUGHPUT` |
| Idle latency | PM QoS `PM_QOS_CPU_DMA_LATENCY` |
| Scheduler | EMS `emstune_boost_timeout()`, `emstune_update_request_timeout()`, `emstune_mode_change()` (`include/linux/ems.h`) |

`pm_qos_update_request_timeout()` and the `*_timeout` EMS calls release the request by
themselves when the duration ends, and PM QoS arbitrates concurrent requests (highest floor
wins): the timers and arbitration the Qualcomm perf daemon does in user space already exist here.

## Kernels

| Base | Kernel | Notes |
|---|---|---|
| LineageOS 24.0 vendor (current test base) | `4.19.325-cip126-st10-g97369af7bbd6` (LineageOS `android_kernel_samsung_universal9830` `97369af7`, HyOS990 series `patches/kernel/lineage/`) | built by `scripts/lineage_kernel.sh` |
| Samsung vendor (default base) | `4.19.325-cip119-st3-ExtremeKRNL-Nexus-v1+` (ExtremeKRNL fork + `patches/kernel/extremekrnl/hyos990/`) | built by `scripts/kernel.sh` |

Both are 4.19 with the same Samsung EMS and Mali driver family, so the driver targets one code
base with two patch series.

## Vendors

| Base | Vendor | Android / API | Perf HAL present |
|---|---|---|---|
| LineageOS | official nightly `lineage-24.0-20261121-nightly-y2s-signed` (y2s vendor, also used on y2slte) | Android 17, SDK 37, `ro.board.api_level=202604`, no VNDK | `android.hardware.power-service.pixel-libperfmgr` (AOSP power hints only) |
| Samsung | SM-G986B `G986BXXSNHYB1` vendor | Android 11, SDK 30, VNDK 30 | Samsung HYPER-HAL (`vendor/Samsung performance boost`) |

## HyperOS donor

- `nezha` OS4.0.5.0.XPACNXM (Android 17), Snapdragon. Donor HALs, for reference only:
  `vendor/bin/hw/vendor.qti.hardware.perf2-hal-service` (+ `libqti-perfd.so`),
  `vendor/bin/hw/vendor.xiaomi.hardware.uniperf-service` (+ `libuniperf_*.so`),
  `vendor/bin/hw/vendor.xiaomi.aidl.mipowerhal@1.0-service`.
- Hint dictionaries (proprietary, kept in `out/extract/hyperos/nezha/*/fs`, not copied here):
  `vendor/etc/perf/perfboostsconfig.xml` (hint → opcodes), `commonresourceconfigs.xml` and
  `targetresourceconfigs.xml` (opcode → Qualcomm kernel node), `odm/etc/UniperfHintMapsConfig.xml`
  (Xiaomi hints).
- System clients: `system_ext/lib64/libmiperfturbo.so`, `libuniperf_client_system.so`,
  `libqti-perfd-client_system.so`, `libuniperfhandlecontroller_jni.so`, `miui-services.jar`,
  `services.jar`.

## Evidence that motivated it (LineageOS base, 27/11/2026)

- In 6 minutes of uptime, system processes and apps looked up `vendor.qti.hardware.perf2.IPerf`
  567 times, `vendor.xiaomi.hardware.uniperf.IUniperf` 35 and `IMiPowerHalAIDLService` 34
  (`out/logs/lineage-live-20261127T0438/`); none exists on the S20+.
- GPU never above 455 MHz on 26/11 (Samsung base) with the stock governor; animations stutter.

## Status

- 27/11/2026: interfaces extracted (`interfaces.md`); first mapping (`mapping.md`: 34 named
  hints, 56 donor hint/type rows with timeouts and resource groups, Qualcomm group → Exynos action);
  driver and HAL not started.
- 27/11/2026: first version written (user request, to test on the device later):
  - kernel driver `modules/exynos990/hyperos_perf/hyperos_perf.c` (patch `0012` of the LineageOS
    kernel series, `CONFIG_HYOS_PERF`): six behaviour classes (touch, scroll, anim, launch, heavy,
    lock) mapping the `VENDOR_HINT_*` ids; per class timed PM QoS floors of the A76/M5 clusters,
    Mali and MIF plus the EMS boost; `/sys/kernel/hyperos_perf/{enable,stats,<class>}` with the
    values `cl1 cl2 gpu mif ems default_ms max_ms` (kHz). Defaults are moderate Exynos 990 steps.
  - vendor HAL `modules/exynos990/hyperos_perf/hal/hyperos_perf_hal.cpp`: IPerf (17 codes) and
    IUniperf (18 codes), raw `libbinder_ndk`, handles kept locally, one write per hint, neutral
    answers for the queries; Xiaomi hint ids only counted for now.
  - port module `vendor/HyperOS performance HAL` (LineageOS base): build, init service, VINTF
    fragments, ueventd rule and the `hyos_perf` SELinux domain (host policy compile passes).
  - Device test pending: check `stats`, then compare frame drops with `enable` 1/0.
- 27/11/2026, second round: patch `0014` (the driver source in `modules/exynos990/hyperos_perf/`
  is the state after it): thermal scenes from `thermal_message/sconfig` (`scene`, `scenes`,
  scene counters in `stats`) and the uniperf hints `0x11A0`/`0x11C0`. The missing schedtune
  groups (`platforms/exynos990/port/system/EAS schedtune groups`) were the reason the EMS top-app tuning never
  applied; the freezer side is Millet (`docs/millet-exynos.md`). Survey in `mapping.md`.
- 27/12/2026: **Exynos 9611 (Galaxy M21s/F41)**: the driver is ported to the 4.14 kernel as patch `0045` of
  `patches/kernel/lineage-universal9611` and `port/vendor/HyperOS performance HAL` serves both platforms. Controls
  there: PM QoS floors and caps of cluster 0 (Cortex-A53 403-1742 MHz) and cluster 1 (Cortex-A73 936-2314 MHz),
  PM_QOS_BUS_THROUGHPUT for the MIF (419-2093 MHz), the Mali-G72 (260-1053 MHz) through the Exynos GPU platform
  clock lock (PMQOS_LOCK slot; no GPU PM QoS class on the 9610 family) and the EMS global boost
  (`gb_qos_update_request`; this EMS has no emstune). The class tunables are "cl0 cl1 gpu mif ems default_ms max_ms"
  and `stats` also shows the GPU floor and boost in force. Motivation: with the amethyst donor the framework looked
  up IPerf/IUniperf about 2,500 times in 6 minutes. Built (object compile, no warnings); device test pending.
