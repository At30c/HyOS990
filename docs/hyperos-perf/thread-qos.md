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

## The Hyper Island and the Mongoose cores (28/12/2026, patch `0035`)

Owner's report: the island animations stutter, worse with the glass material. y2slte 0.4.4, FHD+
60 Hz, Spotify playing in the island, about a minute of expanding, collapsing and opening apps per
run (`dumpsys gfxinfo com.android.systemui`, SurfaceFlinger `--timestats`):

| | Island window janky | SystemUI frames over 16.7 / 33 / 50 ms | SystemUI p90 / p99 |
|---|---|---|---|
| Glass material | 12% | 20.8% / 10% / 6.5% | 34 / 200 ms |
| Frosted glass | 5.9% | 13.7% / 6.2% / 4.3% | 23 / 150 ms |
| Glass, SystemUI main and render threads pinned to cores 4-7 | 2.1% | 6.0% / 3.2% / 2.1% | 10 / 85 ms |
| Glass, pinned to the Mongoose cores 6-7 only | 8.1% | 20.4% / 11.8% / 8.4% | 42 / 300 ms |

- The GPU was not the limit (12% busy, never 90%); SurfaceFlinger composed 22% of the frames on the
  GPU in under 8 ms. The glass doubles the cost of each island frame on the CPU.
- During the island's continuous animation the SystemUI main and render threads ran 84% of the time
  on the A55 cores, with that cluster at 1.82 GHz on average. `SchedBoostService` boosts them only
  for the island transitions (`ISLAND_SHOW_BIG_ISLAND_JANK` and the switches, 0.4-1.3 s;
  `ISLAND_STATE_CHANGE_ANIMATION` is released in the same millisecond), not for the frames after.
- Pinned to cores 4-7 the big cores ran at about 850 MHz on average, less than the 1.2 GHz of the
  unpinned run. Pinned to 6-7 alone, SystemUI fought SurfaceFlinger (level 10, 12 s of cpu in the
  run) for two cores.
- Not the cause: the libhwui self marks (`setTidQosLevel(tid, 9, RT)` in the `CommonPool`
  constructor) go to the `hwuiTask0/1` helper threads, not to the main or render thread; the
  `miuiboosterservice` that libgui's `FramePredict` asks for exists in no partition of nezha, rodin
  or amethyst (clients only).

`0035`: a drawing thread (levels 8 and 9) takes an idle core of the biggest cluster (Mongoose), then
an idle fast core, then the fast core with the most room, ahead of the EMS policy (whose PERF choice
compares the capacity at the current clock, so an idle big core at its lowest clock lost to a busy
little cluster). When the service releases a drawing level, the thread keeps that placement while
each of its sleeps is shorter than `sticky_ms` (1000 ms, at most 2000; 0 turns it off), without
margins or preemption. New tunables `prime_first` (Y) and `sticky_ms`, new counter `stickies`.

Test kernel (Actions `kernel-990.yml` run 52428574253, slot image `967d5883…` with only the Image
swapped and the running device tree as a raw dtb section, since the loader's test path wants an FDT
and the slot image carries a Samsung DT table; one-shot `test_boot.img`, slot `_a` confirmed in misc
`9f`). The tunables were changed live between runs of the same test:

| Test kernel | Island window janky | SystemUI over 16.7 / 33 / 50 ms | SystemUI p99 | SF missed frames | SystemUI threads on the Mongoose / little cores |
|---|---|---|---|---|---|
| `prime_first=Y`, `sticky_ms=100` | 6.8% | 18.0% / 8.0% / 4.7% | 150 ms | 111 | about 60% / 18% |
| `prime_first=N`, `sticky_ms=100` | 10.7% | 26.5% / 10.6% / 5.0% | 105 ms | 100 | about 45% / 15% |
| `prime_first=Y`, `sticky_ms=1000` | 2.3% | 7.3% / 2.8% / 1.3% | 57 ms | 32 | 81-87% / 3% |

The owner felt the same order ("improved", "seems worse", "improved a bit more"). With 1000 ms the big
cores averaged about 1.1 GHz. Battery cost not measured: SystemUI's main and render threads now stay
on the Mongoose cores while the screen keeps drawing.
