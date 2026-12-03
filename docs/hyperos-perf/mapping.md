# Mapping: HyperOS perf hints → Exynos 990 actions (draft, 27/11/2026)

Sources: hint names and types from `android.util.BoostFramework` of the HyperOS `framework.jar`
(`VENDOR_HINT_*`, `Scroll`, `Launch`); timeouts and the resource groups each hint touches from the
donor `vendor/etc/perf/perfboostsconfig.xml` (rows for the nezha target `canoe` and generic rows),
decoded against `commonresourceconfigs.xml` (QTI mpctl v3 opcodes: `(op >> 22) & 0x3F` major,
`(op >> 14) & 0xFF` minor, `(op >> 8) & 0xF` cluster). Only the hint, the duration and the kind
of resource are kept; no Qualcomm value is used. Derived tables: `out/analysis/hyperos-perf/`
(`donor-hints.txt`, `joined.txt`).

## Resource groups (Qualcomm → Exynos)

| Qualcomm group (nodes) | Meaning | Exynos action in `hyperos_perf` |
|---|---|---|
| `sched` (`sched_boost`, busy hysteresis), `sched2` (up/down migrate, smart_freq/IPC levels) | push the boosted work to the big cores and ramp it | EMS: `emstune` boost level for the duration, `ontime`/prefer-perf for the top-app/RenderThread group |
| `cpufreq` (`cpu_min_freq`/`cpu_max_freq` per cluster, WALT adaptive low/high) | floor/cap of each CPU cluster | PM QoS minimum per cluster through the Exynos DVFS manager (`DM_CPU_CL0..2`): A55 / A76 / M5. The donor big/prime clusters map to A76 / M5; levels from the device tree |
| `gpu` (`kgsl-3d0` touch wake, min/max) | wake and floor the GPU | Mali `dvfs_min_lock` (GPU PM QoS) for the duration; touch wake = jump straight to the floor |
| `memlat`, `cpubw hwmon`, `llcbw hwmon` (DDR/LLCC bandwidth floors) | memory bandwidth floor | PM QoS MIF minimum (`DM_MIF`) |
| `power collapse` (`cpu_dma_latency`, LPM bias) | keep CPUs out of deep idle | PM QoS `cpu_dma_latency` for the duration |
| `core hotplug` (`core_ctl/not_preferred`) | avoid some cores | no direct equivalent (Exynos does not hotplug for perf): covered by the EMS placement |
| `display off`, `misc` (storage clock), `video`, `MPAM group` | Qualcomm-specific | ignored (no-op, accepted) |

## Hints

| Hint | Name (BoostFramework) | Type | Donor timeout (ms) | Resource groups |
|---|---|---|---|---|
| 0x00001081 | FIRST_LAUNCH_BOOST | 1 | 600 | core hotplug, cpubw hwmon, cpufreq, gpu, memlat, misc, power collapse, sched, sched2 |
| 0x00001081 | FIRST_LAUNCH_BOOST | 2 | 2000 | core hotplug, cpufreq, gpu, memlat, misc, power collapse, sched, sched2 |
| 0x00001081 | FIRST_LAUNCH_BOOST | 3 | 15000 | cpubw hwmon, cpufreq, misc, power collapse, sched, sched2 |
| 0x00001081 | FIRST_LAUNCH_BOOST | 5 | 600 | core hotplug, cpubw hwmon, cpufreq, gpu, llcbw hwmon, misc, power collapse, sched, sched2 |
| 0x00001081 | FIRST_LAUNCH_BOOST | 10 | 2000 | core hotplug, cpubw hwmon, cpufreq, gpu, memlat, misc, sched, sched2 |
| 0x00001081 | FIRST_LAUNCH_BOOST | 103 | 2000 | sched |
| 0x00001081 | FIRST_LAUNCH_BOOST | 104 | 2000 | sched |
| 0x00001083 | ANIM_BOOST | - | 400 | cpufreq, sched2 |
| 0x00001086 | MTP_BOOST | - | - | cpufreq, sched |
| 0x00001088 | PACKAGE_INSTALL_BOOST | - | - | cpufreq, sched |
| 0x00001089 | ROTATION_LATENCY_BOOST | - | 1500 | cpufreq, sched, sched2 |
| 0x00001090 | ROTATION_ANIM_BOOST | - | 1000 | gpu |
| 0x00001091 | PERFORMANCE_MODE | - | - | cpufreq, memlat, misc, power collapse, sched, sched2 |
| 0x000010AC | SCENARIO_CPU_GPU | - | - | MPAM group, core hotplug, cpubw hwmon, cpufreq, memlat, misc, power collapse, sched, sched2 |
| 0x000010AD | SCENARIO_CPU_AGGRESSIVE | - | - | core hotplug, cpubw hwmon, cpufreq, memlat, misc, power collapse, sched, sched2 |
| 0x000010AA | SCENARIO_GPU | - | - | MPAM group, cpufreq, memlat |
| 0x000010AB | SCENARIO_CPU | - | - | MPAM group, core hotplug, cpubw hwmon, cpufreq, memlat, misc, power collapse, sched, sched2 |
| 0x00001041 | ? | - | 0 | display off |
| 0x00001040 | ? | - | 0 | display off |
| 0x00001053 | ? | - | 0 | misc |
| 0x00001094 | ? | 30 | 0 | memlat, sched |
| 0x00001094 | ? | 45 | 0 | memlat, sched |
| 0x00001094 | ? | 60 | 0 | memlat, sched |
| 0x00001094 | ? | 90 | 0 | memlat, sched |
| 0x00001094 | ? | 120 | 0 | memlat, sched |
| 0x00001094 | ? | 144 | 0 | memlat, sched |
| 0x00001094 | ? | 165 | 0 | memlat, sched |
| 0x00001094 | ? | 180 | 0 | memlat, sched |
| 0x00001094 | ? | 185 | 0 | memlat, sched |
| 0x00001094 | ? | 240 | 0 | memlat, sched |
| 0x0000109B | ? | 30 | 0 | memlat, sched |
| 0x0000109B | ? | 45 | 0 | memlat, sched |
| 0x0000109B | ? | 60 | 0 | memlat, sched |
| 0x0000109B | ? | 90 | 0 | memlat, sched |
| 0x0000109B | ? | 120 | 0 | memlat, sched |
| 0x0000109B | ? | 144 | 0 | memlat, sched |
| 0x0000109B | ? | 165 | 0 | memlat, sched |
| 0x0000109B | ? | 180 | 0 | memlat, sched |
| 0x0000109B | ? | 185 | 0 | memlat, sched |
| 0x0000109B | ? | 240 | 0 | memlat, sched |
| 0x00001098 | ? | 0 | 2000 | gpu, video |
| 0x00001099 | ? | 0 | 2000 | gpu |
| 0x0000109A | ? | 0 | 2000 | video |
| 0x00001097 | ? | 0 | 5000 | cpufreq |
| 0x000010A8 | ? | 0 | 5000 | cpufreq |
| 0x00001080 | SCROLL_BOOST | 1 | - | core hotplug, cpubw hwmon, cpufreq, power collapse, sched |
| 0x00001080 | SCROLL_BOOST | 2 | - | core hotplug, cpufreq, sched |
| 0x00001080 | SCROLL_BOOST | 3 | - | core hotplug, cpufreq, sched |
| 0x000010A6 | ? | 1 | 100 | core hotplug, cpubw hwmon, cpufreq, power collapse, sched |
| 0x000010A6 | ? | 2 | 100 | core hotplug, cpufreq, sched |
| 0x000010A6 | ? | 3 | 100 | core hotplug, cpufreq, sched |
| 0x000010A7 | ? | 1 | 2000 | cpufreq, sched |
| 0x00001087 | DRAG_BOOST | 1 | 0 | core hotplug, cpufreq, power collapse, sched |
| 0x00001087 | DRAG_BOOST | 2 | 0 | core hotplug, cpufreq, sched |
| 0x00001087 | DRAG_BOOST | 3 | 0 | core hotplug, cpufreq, sched |
| 0x000011C0 | ? | 1 | 4000 | cpufreq, gpu, memlat, misc, power collapse, sched |

Type values: `Scroll` VERTICAL 1, HORIZONTAL 2, PANEL_VIEW 3, PREFILING 4; `Launch` BOOST_V1 1,
BOOST_V2 2, BOOST_V3 3, BOOST_GAME 4, ACTIVITY_LAUNCH_BOOST 10, TYPE_SERVICE_START 0x64,
TYPE_START_PROC 0x65, TYPE_START_APP_FROM_BG 0x66, TYPE_ATTACH_APPLICATION 0x67,
TYPE_FAST_LAUNCH 0x69. `0x1094`/`0x109B` take the display refresh rate as type (30–240): they
retune for the current frame rate. Unnamed IDs are vendor-internal hints (sent by Xiaomi code or
by the perf HAL itself); their senders are still to be found.

Other `BoostFramework` hints with no donor row (accepted, mapped after measuring):
`FIRST_DRAW` 0x1042, `TAP_EVENT` 0x1043, `DRAG_START/END` 0x1051/0x1052, `PIN/UNPIN_FILE`
0x105e/0x105f, `SUBSEQ_LAUNCH_BOOST` 0x1082, `ACTIVITY_BOOST` 0x1084, `TOUCH_BOOST` 0x1085,
`APP_UPDATE` 0x1092, `KILL` 0x1093, `BOOST_RENDERTHREAD` 0x1096, `PASS_PID` 0x109c,
`IME_LAUNCH_EVENT` 0x109f, `BINDAPP` 0x10a0, `WARM_LAUNCH` 0x10a1, `PKG_INSTALL/UNINSTALL`
0x10a3/0x10a4, `EXIT_ANIM_BOOST` 0x10a9, `BM_CPU_CORECTL_L` 0x10b1, `BM_THP_UPDATE` 0x10b2.

## Survey of 27/11/2026

- **`UniperfHintMapsConfig.xml`** (nezha `odm/etc`): for `target="qcom"` every Xiaomi uniperf
  hint keeps the QTI id and type: `0x1081` launch (types 1, 4 game, 10 0.6 s, 103 attach,
  105 fast), `0x1082` hot/resume/warm launch (1, 2, 3), `0x1080` scroll (1 heavy, 2 medium,
  4 light), `0x1087` drag, `0x1085` touch up (1, 3) and ticket scenario (2). The only id that is
  not in `BoostFramework` is `0x11A0` (SpeedUI scene, types 1, 2, 10, 11, timeout 2000 ms). The
  HAL already forwards `IUniperf` hints in 0x1000–0x11FF as ordinary hints; the driver puts
  `0x11A0` in the scroll class and the unnamed donor `0x11C0` (4 s, cpufreq/gpu/memlat/sched) in
  the heavy class (patch `0014`).
- **`perfSetTidQos*` / `perfSetTaskRtg` / `perfResetTaskRtg` / `perfSetMiSched*`**: no Java
  caller (the system_server client only uses hints, locks and freq levels). The native callers
  are `libuniperf_client_system.so` users: `audioserver` (`libaudioflingerimpl.so`,
  `libaudiopolicyservice*.so`, audio thread QoS) and `libuniperfhandlecontroller_jni.so`. The
  audio threads already run SCHED_FIFO; moving them between schedtune groups would fight the task
  profiles, so the HAL keeps answering success without acting. On Exynos the per-thread
  equivalent would be the schedtune group of the thread (EMS indexes everything by `st_idx`).
- **Schedtune groups were missing** (`/dev/stune/{top-app,foreground,background,...}` never
  created: the Android 11 Samsung system `init.rc` made them, the HyperOS one does not), so no
  task profile reached the EMS boosts of `init.exynos990.rc`. Fixed by
  `platforms/exynos990/port/system/EAS schedtune groups`.
- **Thermal scenes**: HyperOS writes its scene to `thermal_message/sconfig` (system_server
  `MiuiBatteryServiceImpl`, PowerKeeper); the scene → config mapping is in encrypted
  `thermal-*.conf`. `hyperos_perf` now counts each scene (`stats`: `scene N count`), shows the
  current one (`scene`) and applies optional caps per scene (`scenes`, empty by default).
- **Freezer**: HyperOS CN freezes with GreezeManager + Millet, not with the Google freezer
  (see `docs/millet-exynos.md`, patch `0013`).
- **Game Turbo**: Joyose is not in the nezha CN firmware; the touch game mode goes through the
  `ITouchFeature` HAL (`fix_active_mode`) and the game launch boost through `0x1081` type 4.

## Still to map

- Which hints HyperOS really sends on this port and how often (`/sys/kernel/hyperos_perf/stats`
  after normal use) and the scene numbers of `sconfig`.
- migt (`/sys/module/migt`, launcher `migt_file` denial) and mi_sched: Xiaomi kernel interfaces
  without public 4.19 sources.
