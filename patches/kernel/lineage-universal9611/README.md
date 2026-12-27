# HyOS990 series for the Exynos 9611 kernel

Applied by `scripts/exynos9611_kernel.sh` on the LineageOS 24.0 kernel 4.14 of Parbindar7
(`android_kernel_samsung_universal9611`, commit in `scripts/dependencies.sh`), for the Galaxy F41 / M21s (both SM-F415F). Ported on
20/12/2026 from `patches/kernel/lineage` (kernel 4.19 of the Exynos 990), whose README gives the content, origin
and credits of each number. `0035` holds the hunks rewritten for this tree and `0036` a build fix for GNU make 4.4.
GPL-2.0 like the files they change; KernelSU-Next keeps its own license.

Left out for now: the performance parts (`0012`-`0014`, `0027`, `0033`) and what belongs to S20 hardware (`0020`, `0025`,
`0029`). On the M21s since 20/12/2026 (OrangeFox and the first HyperOS boots). `0039` (zram with a
backing device that is not a loop) comes from a panic of those boots.
`0041` (21/12/2026) backports `dm-user` for the Android 17 snapuserd (compressed virtual A/B updates): `dm-user.c` and its
UAPI header from the 4.19 LineageOS universal9830 tree (Android Common Kernel module by Palmer Dabbelt / Google, GPL-2.0+),
with the embedded mempool of 4.18+ turned into a `mempool_create_kmalloc_pool` pointer; `CONFIG_DM_USER=y`.
`0042` (24/12/2026) gives a slot not confirmed yet (the first boots after an A/B update) a 900 s boot deadline
instead of 300 s: on the M21s the first boot after an update compiled the ART boot image and optimized the apps for
longer than 300 s and the timer rebooted it. A deadline set with `hyos.boot_timeout=` is kept.

`0004` imports KernelSU-Next **v3.4.0-legacy** (`8af3d4fec33b`) instead of the `e5f5ec998de8` of the Exynos 990 LineageOS
series (20/12/2026): the pair of the Manager v3.4.0 (33294), which gave root on the S20+ ExtremeKRNL kernel. Its Kbuild pins
the version (33294, tag v3.4.0-legacy): the kernel built on GitHub Actions has no KernelSU git checkout and reported 30401,
which every Manager refused. `0007` is ported to that version (no READ_ONCE in the rc_hooked block there).
`0043` (26/12/2026) turns on `CONFIG_SLUB_DEBUG` for `/proc/slabinfo`: the M21s showed about 300 MB of unreclaimable slab
that could not be split by cache. The debug checks stay off (no `slub_debug=` on the command line).
`0044` (27/12/2026) ports Millet, the Xiaomi frozen framework HyperOS GreezeManager thaws frozen apps with, from the Exynos
990 series (`0013`; Xiaomi sm8250 sources, GPL-2.0): same `drivers/xiaomi/millet`, hooks at the matching places of the 4.14
binder, binder_alloc and signal code, netlink 29 (`docs/millet-exynos.md`).
