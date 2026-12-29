# Memory on 8 GB: the HyperOS lmkd and the Dalvik heap (S20+, 25/12/2026)

The owner's report: the system still stutters when leaving apps, mostly apps with a Hyper Island
notification, and it is the same problem as on the M21s (`devices/f41/AGENTS.md`, 24/12/2026): the
memory settings come from the nezha donor (12/16 GB) and must follow an 8 GB phone. The S20+ LTE has
7.6 GB usable; the 5G model has 12 GB and runs the same ROM.

## The HyperOS lmkd (OS4.0.7, `system/bin/lmkd`, SHA-256 `9d7c5a92…`)

Another build than the M21s one (`4b4a42ce…`), with the same `persist.sys.mmms.*` table and
`lmkd.reinit` (properties reloaded without a restart). Read from its code (llvm-objdump; each
`property_get` result is stored after the next key is loaded):

| Kill | Reason / min_adj | Trigger | Default | 8 GB value |
|---|---|---|---|---|
| PSI critical | — | complete stall over `persist.sys.mi.psi_complete_stall` | 70 ms | 700 ms (AOSP) |
| "cw" | 254 / 702 | kernel free pages below `mi_mms_freemem_throttled_thread` (19200 pages, 75 MB) and, only with `persist.sys.mmms.mediummem.thread.enable`, memavailable below `persist.sys.mmms.cwpm.thread` | check off | on, 102400 pages (400 MB) |
| "free is low with low file page" | 55 / 700 | `persist.sys.mmms.file_page_clean` (default true; with `persist.sys.mmms.cwpm.enable` also `file_page_kill`), a low free memory and the file cache (`Cached`) below `persist.sys.mmms.file.thrashing.page.thread` | 393216 pages (1.5 GB) | 153600 pages (600 MB, the second default the lmkd keeps for that key) |

min_adj 700 and 702 reach the previous app and every cached one: the app the user just left is
killed, the next switch is a cold start. The 75 MB free trigger is met almost all the time (the
phone keeps 70-200 MB free with zram and the file cache), and 1.5 GB is above this phone's whole
file cache after a few apps (about 1.1 GB).

## Measured on the S20+ LTE

`s20bench_dev.sh` (scratchpad; the M21s benchmark without the framework restart, the phone is
unlocked by the owner): 14 installed apps x 2 rounds with `am start -W`, home after each app; values
set live with `setprop` and `lmkd.reinit`:

| | Cold launches | Average | lmkd kills | Available at the end |
|---|---|---|---|---|
| As shipped | 22 / 27 | 1463 ms | 31 (cw, file page, thrashing) | 1.8 GB |
| + PSI 700 ms, cw check | 19 / 28 | 1131 ms | 26 (all reason 55) | 1.6 GB |
| + file cache 600 MB | 8 / 27 (round 2: 0) | 1056 ms | 0 | 1.1 GB, 3.1 GB in zram |

The cost is more zram: with 14 heavy apps kept, the memory PSI "full" reached ~10 % during the
benchmark; the AOSP thrashing checks of the same lmkd still kill when thrashing gets high. The
miui-services memory cleaner (IMR) picks its first (8 GB) values on this phone and was not changed;
its kills (`clean_up_mem`) stayed at 9-14 per run. zram `page-cluster` is already 0
(`init.exynos990.rc` of the LineageOS vendor).

Module: `platforms/exynos990/port/system/Memory tuning for 8 GB`.

## Dalvik heap

The LineageOS y2s vendor sets the AOSP 6 GB profile (16m, 256m, 512m, 0.5, 8m, 32m), the same as
nezha; AOSP has no larger phone profile. The stock S20+ firmware (G986BXXSNHYB1, also on the 12 GB
model) uses 8m, 256m, 512m and Samsung's lean free-space policy 0.75, 2m, 8m, the line the M21s took
with the AOSP 2 GB policy. Module: `devices/y2s/port/vendor/Dalvik heap of the stock S20+`. Read by
zygote at start, so it was not measured live (a framework restart asks for the owner's PIN); to
check after the next image.

## Reclaim: swappiness and the kswapd watermarks

The owner then felt the stutters a little more often: with the apps kept, the memory pressure moved to the kernel
reclaim. The LineageOS `init.exynos990.rc` writes `swappiness 60` when the boot completes (after `swapon_all`), over the
100 HyperOS writes in its `init.rc` (early-init, "Performance_MemoryEnhance"); with 60 the kernel drops the file cache
before anonymous memory, so the code pages of SystemUI and the launcher were read back from flash on every app exit
(12 hours of use: 25 M file refaults, 69 k direct reclaim stalls). This kernel takes up to 200
(`CONFIG_INCREASE_MAXIMUM_SWAPPINESS`; file scan weight 200 - swappiness), and the stock Samsung firmware of this phone
runs its `sswap` with 160 and 130 (G986BXXSDEVB1 `init.exynos990.rc`, `sswap -d 10 -x 160 -y 130`). The default
`watermark_scale_factor` 10 left a 7.6 MB gap between the low and high watermarks (on top of the 54 MB
`extra_free_kbytes` the framework computes from the screen), so kswapd woke for tiny batches and apps fell into direct
reclaim.

`scratchpad s20bench2.sh`: the same 14 apps x 2 rounds plus the reclaim counters (/proc/vmstat), the memory PSI totals
and the SurfaceFlinger frame timeline (`dumpsys SurfaceFlinger --timestats`); values set live, one run each, the file
cache threshold of the lmkd at 600 MB in all of them:

| | 60 (as shipped) | 100 | 160 | 160 + `watermark_scale_factor` 100 |
|---|---|---|---|---|
| Janky frames | 24.4 % (1773 / 7257) | 19.3 % | 17.0 % | 12.9 % (1014 / 7889) |
| App deadline misses | 1239 | 932 | 783 | 664 |
| File refaults | 6.05 M | 4.38 M | 2.13 M | 1.80 M |
| Direct reclaim stalls | 57 k | 43 k | 26 k | 14 k |
| Memory PSI some / full | 57 / 23 s | 48 / 19 s | 30 / 15 s | 34 / 23 s |
| Average launch | 1335 ms | 1176 ms | 687 ms | 625 ms |

The battery was at 36-44 C (later runs hotter, so the trend is not a cooling effect). The PSI full time of the last run
grew while the janky frames and the direct reclaim fell; PSI counts kswapd reclaim as a memory stall, and that run
swapped more (1.3 M swap-ins). Module `platforms/exynos990/port/vendor/Memory reclaim for zram`: the vendor line becomes
swappiness 160 and `watermark_scale_factor` 100 (the gap HyperOS can also set through its
`vendor.watermark_scale_factor` trigger in `init.rc`); raised to 200 after the Hyper Island traces below. Live on the
phone until its next reboot.

## Hyper Island traces (25/12, afternoon)

The owner: the Hyper Island animations still stutter on the S20+, while the M21s got better. Perfetto traces (scratchpad
`island_trace.cfg`, `tr.sh`: a 30 min timer island, Spotify playing, four or five app exits with `am start` and Home,
sched, frequency, atrace gfx/view/wm and the SurfaceFlinger frame timeline; `trace_processor_shell` from
`out/tools/perfetto`):

- **The 600 MB file-cache threshold drowned the phone.** After the benchmarks and a morning of use, lmkd killed nothing:
  5.8 GB in zram (SystemUI alone 369 MB), kswapd 15 s of CPU in a 26 s trace (10 s on the M5 cores), direct reclaim
  everywhere (82 s summed over the threads in 22 s, including the Mali driver thread of SystemUI), 48 % of the SystemUI
  frames janky. With 1 GB (262144 pages) lmkd killed 12 small cached processes in a minute, the direct reclaim fell to
  14 s and the janky SystemUI frames to 19 %. The module now uses 1 GB.
- **A burst of full-screen buffers on every return home.** When an app closes, the launcher (`1.raster`) and its two
  `LauncherOverlayWindow`s (`com.android.quicksearchbox` and `com.miui.personalassistant`, invisible, alpha 0) allocate
  about 20 graphics buffers within 150 ms, most of them 1440x3200 (18.3 MB each, AFBC), 10-35 ms each: about 300 MB
  right when the exit animation starts. kswapd then reclaimed about 700 MB in 20 s with three exits. On the M21s
  (1080x2340) the same buffers are 10 MB. FHD+ (1080x2400, offered by the resolution switch) would cut them by 44 %;
  not measured yet.
- **The Hyper Island window draws all the time while music plays** (`DynamicIslandWindow` about 60 frames per second,
  13-17 ms per frame at 60 Hz), so any contention makes it miss frames.
- **EMS in power-scenario mode.** The LineageOS `powerhint.json` keeps `EmsTuneReqMode` at power-scenario (little cores
  weighted 1280 against 200 and 20-25) and switches to the normal mode only during the `INTERACTION` boost (0.78 s on
  average), so the exit animation after the finger lifts runs in power-scenario. Making power-scenario schedule like the
  normal mode, or adding a schedtune boost and prefer_idle to foreground and top-app (the M21s fix, uclamp there), did not
  change the janky frames measurably (19-22 % either way); not kept.
- **HWUI Vulkan.** The LineageOS y2s vendor sets `ro.hwui.use_vulkan=true` (the M21s vendor does not, OpenGL there).
  SystemUI on `skiagl` (live, SystemUI restarted): launcher janky frames 24 -> 14 %, the island frames slower (13.5 ->
  17.4 ms) and more SystemUI CPU; not conclusive, not kept.
- **The long frames are the Mali driver reclaiming memory.** The SystemUI frames over 50-100 ms (the visible stutter)
  are spent in `vkQueueSubmit` on the RenderThread, asleep, while the driver thread `mali-cmar-backe` of the same process
  is in direct reclaim (650 ms of it inside 1.6 s of long submits): the GPU needs pages for the frame, the Mali device
  pool (`/sys/devices/platform/18500000.mali/mem_pool_size`, max 16384 pages) was down to 6 pages, so every allocation
  went to the kernel. The count of long frames follows the direct reclaim in SystemUI (2.5 s -> 43 frames over 100 ms;
  0.15 s -> 1-12). `watermark_scale_factor` 100 vs 200 alternated: under pressure SystemUI frames over 50 ms 43 vs 13,
  launcher 23 vs 5, direct reclaim in both 613 vs 106 ms per 22 s; once lmkd at 1 GB had cleared the excess, both were
  smooth (7 vs 2, no reclaim). `Memory reclaim for zram` now writes 200 (low about 200 MB, high about 360 MB free).
- Also seen: the Samsung sensors HAL `HubConnection` thread uses 2-4 s of a little core per 22 s.

## 29/12: the watermark never reached the kernel; TikTok and BitChord

The owner: everything that plays media stutters (TikTok, BitChord), and has since the start of the project; the Hyper
Island too, with the frosted material as well. On 0.4.4 (y2slte, phone up 9 h) `watermark_scale_factor` was the kernel
default 10. `vendor.watermark_scale_factor=200` was in `/vendor/build.prop`, but init loads that file as `vendor_init`,
and `vendor_wmark_prop` is a platform property type (init and system_server may set it), so init dropped the line at
every boot and the HyperOS trigger never ran. The 25/12 numbers above were all measured with the value set live. The
property now comes from the system module `Memory tuning for 8 GB` (`/system/build.prop`, loaded as init, which may set
any property); `Memory reclaim for zram` keeps the swappiness (160 on the phone, as intended).

About 2.5 min of TikTok and BitChord per run, the owner scrolling (`/proc/vmstat` deltas, SurfaceFlinger timestats):

| | Watermark 10 (as shipped) | 150 (live) | 150 + lmkd limits (below) |
|---|---|---|---|
| Window | 154 s | 344 s | 161 s |
| Direct reclaim stalls | 4744 (31/s) | 6482 (19/s) | 21 (0.1/s) |
| Swap-ins | 1983 pages/s | 1512 pages/s | 1186 pages/s |
| Major faults | 2205/s | 1732/s | 1424/s |
| Janky frames, all layers | 11.7 % | 7.1 % | 8.4 % |

- In the first run lmkd killed nothing while 1.2 GB came back from zram and 1.8 GB went to it; SurfaceFlinger missed
  152 frames waiting for a CPU. The video decoder is the Exynos hardware one (`c2.exynos.h264.decoder`), not software:
  media apps simply allocate a lot at once, and with a 7 MB gap between the low and high watermarks every burst fell
  into direct reclaim.
- The third run is not a clean comparison: the recents were cleared at its start (HyperOS `OneKeyClean`, about 20
  processes killed), and lmkd again killed nothing. The owner felt the memory was the problem. The limits tried there
  are the AOSP lmkd ones that the amethyst and rodin product build.prop carry and this phone lacks (no `ro.lmk.*` at
  all; per the owner, on stock Xiaomi phones they come with the vendor, which the port replaces): `thrashing_limit` 30,
  `thrashing_limit_decay` 50, `swap_free_low_percentage` 20, `swap_util_max` 90, `psi_complete_stall_ms` 150, set as
  `persist.device_config.lmkd_native.*` (lmkd reloads them by itself; they survive a reboot). Not in a module.
- The system knows its RAM: the Samsung bootloader passes `androidboot.ddr_size=8` and `dram_info=01,07,00,8G`, and the
  HyperOS `PeriodicCleanerService` (miui-services.jar) computes 8 GB and picks its 8 GB tables. ActivityManager keeps
  `max_cached_processes` at 1000 (HyperOS leaves the cached app limit to its own cleaners and lmkd).
- A raised minimum clock on the big cores (live `scaling_min_freq`) did not hold: the LineageOS power HAL
  (`pixel-libperfmgr`) wrote its defaults back after 16 s.
- Also seen: the Broadcom GNSS driver work queue (`kworker/u18:*-bcm477x_wq`) plus `spi14` use about a quarter of a
  little core with no location request active, and `HubConnection` about 10 % of one (Google Play Services activity
  recognition streams sensors).

## Still open

- The Hyper Island exit animation itself (SystemUI): its janky frames did not change in these runs
  (2.1-2.8 %, 95th percentile 32-38 ms in `gfxinfo`); the owner's feel after these settings decides
  whether a trace of that animation is next.
- The M21s lmkd build was not checked for the reason 55 path, and its vendor writes swappiness 80 on boot
  (`init.exynos9611.rc`); its module already scales the watermarks to 4 GB.
- The FHD+ resolution against the full-screen buffer burst on every return home (owner to try).
- The Samsung sensors HAL `HubConnection` load, and the GNSS work queue load with location off.
- Whether the AOSP lmkd limits of the other Xiaomi phones (29/12) go into a module, against the 25/12 choice of fewer
  kills; check the first build with the watermark fix before deciding.
- SystemUI still takes many swap-ins (its anonymous memory ages out while other apps run; everything is in the root
  memory cgroup, no per-app memcg); memcg v1 has no `memory.low` to protect it.
