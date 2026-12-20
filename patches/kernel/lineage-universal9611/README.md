# HyOS990 series for the Exynos 9611 kernel

Applied by `scripts/exynos9611_kernel.sh` on the LineageOS 24.0 kernel 4.14 of Parbindar7
(`android_kernel_samsung_universal9611`, commit in `scripts/dependencies.sh`), for the Galaxy F41 / M21s (both SM-F415F). Ported on
20/12/2026 from `patches/kernel/lineage` (kernel 4.19 of the Exynos 990), whose README gives the content, origin
and credits of each number. `0035` holds the hunks rewritten for this tree and `0036` a build fix for GNU make 4.4.
GPL-2.0 like the files they change; KernelSU-Next keeps its own license.

Left out for now: the performance parts (`0012`-`0014`, `0027`, `0033`) and what belongs to S20 hardware (`0020`, `0025`,
`0029`). On the M21s since 20/12/2026 (OrangeFox and the first HyperOS boots). `0039` (zram with a
backing device that is not a loop) comes from a panic of those boots.
