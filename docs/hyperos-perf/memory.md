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
`vendor.watermark_scale_factor` trigger in `init.rc`). Live on the phone until its next reboot.

## Still open

- The Hyper Island exit animation itself (SystemUI): its janky frames did not change in these runs
  (2.1-2.8 %, 95th percentile 32-38 ms in `gfxinfo`); the owner's feel after these settings decides
  whether a trace of that animation is next.
- The M21s lmkd build was not checked for the reason 55 path, and its vendor writes swappiness 80 on boot
  (`init.exynos9611.rc`); its module already scales the watermarks to 4 GB.
- SystemUI still takes many swap-ins (its anonymous memory ages out while other apps run; everything is in the root
  memory cgroup, no per-app memcg); memcg v1 has no `memory.low` to protect it.
