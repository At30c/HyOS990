# Thread QoS: the HyperOS animation boost on the Exynos scheduler

While an animation runs (control center, island, recents, opening and closing an app, touch),
`SchedBoostService` in system_server raises the main and render threads of the app that draws it:

```
SchedBoostService -> QcomSchedBoost -> QosController.setTidQosLevel(tid, 9, RT) -> libxqos.so
  -> ioctl on /dev/xr_fbt
```

Only Xiaomi kernels have that device. Without it libxqos logs "QoS device not available, disabling
QoS support" and drops every request, while `QcomSchedBoost` still logs each one as done. Found on
19/12/2026 while looking for other settings like the SurfaceFlinger core list.

## Interface

Read from `libxqos.so` (HyperOS OS4.0.5.0.XPACNXM) and `android.urm.QosLevelV2`/`QosSchedType`.

| ioctl | Argument | Use |
|---|---|---|
| `_IOW('x', 7, 8)` | `u32 mask`, `s32 tid` | level in bits 0-3, type in 4-5 (0 normal, 1 RT, 2 VIP), thread group in 6-7 |
| `_IOWR('x', 9, 8)` | `u32 mask` (out), `s32 tid` | current level |
| `_IOW('x', 11, 8)` | `u32 enable`, `s32 tid` | async binder flag (accepted, does nothing) |

Levels: 0 normal, 3-5 high, 6 draw without focus, 7 input, 8 animation, 9 draw with focus,
10 composition. `/dev/xr_perf_actuator` is the older interface (`ro.vendor.qos.v1.enable`), unused.

## Driver

Kernel patch `0033` (`drivers/xiaomi/xr_fbt`, our own code). The driver stores the level in the task;
from level 8 up the EMS hooks (`include/linux/hyos_qos.h`) act on it:

- the thread takes the fast cores (capacity above the lowest) while one of them has room, with the
  EMS PERF policy; otherwise the normal choice stands;
- a util margin (`task_boost`) and a frequency margin on the core where it is queued (`freq_boost`);
- it preempts threads of a lower level on wakeup. It stays CFS, so a thread that never sleeps cannot
  starve the others.

Level 10 (composition) only gets the fast cores and the preemption, no margins: it runs on every frame.

A request for another process needs `CAP_SYS_NICE`. Threads that mark themselves (libhwui, libgui) are
accepted and ignored: they never release the level and would hold the fast cores. The exception is
level 10 with `CAP_SYS_NICE`, which SurfaceFlinger sets on its own threads: every app waits for it to
give a buffer back.

`/sys/module/xr_fbt/parameters` (root): `enabled`, `task_boost`, `freq_boost` (0-100, default 60),
`prefer_fast`, `preempt`, and the read-only counter `boosts`. The node gets 0666 and the HyperOS type
`migt_dev` from the port module `vendor/Xiaomi thread QoS device`.

## Measurements

y2slte, control center opened and closed by `cmd statusbar` 7 times a run, 4 runs per cell,
interleaved, SurfaceFlinger on cores 4-7. Frame time of SystemUI (`dumpsys gfxinfo`), in ms. "Busy"
has 8 endless loops in the foreground groups.

| | p50 | p90 | p95 | p99 |
|---|---|---|---|---|
| Idle, driver off | 25 | 39 | 51 | 74 |
| Idle, 30% | 18 | 32 | 46 | 87 |
| Idle, 60% | 16 | 29 | 41 | 70 |
| Busy, driver off | 21 | 56 | 83 | 158 |
| Busy, 30% | 19 | 44 | 63 | 169 |
| Busy, 60% | 18 | 39 | 59 | 139 |

The janky frame percentage barely moves (1.26% to 1.22% idle, 1.99% to 1.81% busy): its count in this
test is nearly the same in every run. A replacement `libxqos` that only set the affinity and
`SCHED_FIFO` from userspace was tried first: p95 51 to 44 ms idle, and worse than nothing when busy
(66 to 74 ms). Battery cost not measured.

Spotify player, 35 s of the same gestures recorded by hand before and after (Perfetto), y2slte. Four
things changed together (level 10 for SurfaceFlinger, patch `0034`, Spotify compiled with
`-m speed`, a fresh boot), so this shows the total and not the share of each:

| | Before | After |
|---|---|---|
| Main thread frames over 16 ms | 293 of 1,239 | 54 of 1,419 |
| Over 50 ms / over 100 ms | 40 / 14 | 5 / 1 |
| Longest frame | 352 ms | 133 ms |
| SurfaceFlinger waiting for a cpu | 6,490 ms | 378 ms |
| Render thread waiting for a buffer | 8,356 ms, 340 ms at worst | 350 ms, 17 ms at worst |
| ueventd cpu | 5,639 ms | below the top 16 |
