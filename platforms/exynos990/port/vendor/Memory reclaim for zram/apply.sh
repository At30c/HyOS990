#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: memory reclaim for zram on the LineageOS vendor (25/12/2026).
#
# swappiness: HyperOS writes 100 in its init.rc (early-init, "Performance_MemoryEnhance") and sizes its memory
# management for it (an 8 GB zram, the lmkd thresholds, the ExtM writeback). The LineageOS init.exynos990.rc wrote 60
# again when the boot completed (right after swapon_all), so the kernel dropped the file cache before anonymous memory:
# the code pages of SystemUI and the launcher were read back from flash on every app exit, the stutter the owner
# reported. This kernel takes up to 200 (CONFIG_INCREASE_MAXIMUM_SWAPPINESS; the file list is scanned with weight
# 200 - swappiness); the stock Samsung firmware of this phone runs its sswap with 160 and 130 (G986BXXSDEVB1
# init.exynos990.rc: "sswap -d 10 -x 160 -y 130"). 160 measured best of 60, 100 and 160.
#
# watermark_scale_factor: the default 10 (0.1 % of RAM) left a 7.6 MB gap between the low and high watermarks, so
# kswapd woke for tiny batches and apps fell into direct reclaim; 100 (1 %) halved the direct reclaim stalls of the
# launch benchmark. The Hyper Island traces then showed the long SystemUI frames (50-190 ms) inside vkQueueSubmit while
# the Mali driver thread reclaimed memory for its pages (its 64 MB pool was empty): every return home allocates about
# 20 full-screen buffers at once. 200 (2 %; low about 200 MB, high about 360 MB free with the AOSP extra_free_kbytes
# from the screen size) cut the SystemUI frames over 50 ms from 43 to 13 and the launcher ones from 23 to 5 under
# pressure. It is not written here: vendor rc commands run as vendor_init, which may write the vendor proc_swappiness
# but not the platform proc_watermark_scale_factor (the first test vendor kept 10). The system module
# "Memory tuning for 8 GB" sets vendor.watermark_scale_factor, which the HyperOS init.rc ("Performance_UnfairMem") writes
# as init; the same property is the base of its disabled UnfairMemoryAllocation (miui-services.jar). It cannot live in
# this module's props.txt either: init loads /vendor/build.prop as vendor_init, which may not set the platform
# vendor_wmark_prop, and dropped the line at every boot (29/12/2026).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
swappiness=160
rc=$HYOS_PARTITION_DIR/etc/init/init.exynos990.rc
[[ -f $rc ]] || fail 'init.exynos990.rc missing.'
grep -q 'HYOS990-RECLAIM' "$rc" && fail 'reclaim edit already present (applied twice?)'
n=$(grep -c '^    write /proc/sys/vm/swappiness 60$' "$rc" || true)
[[ $n == 1 ]] || fail "expected one 'write /proc/sys/vm/swappiness 60' in init.exynos990.rc, found $n."
n=$(grep -c "swappiness\\|watermark_scale_factor" "$rc" || true)
[[ $n == 1 ]] || fail "init.exynos990.rc sets swappiness or watermark_scale_factor elsewhere ($n lines); check the new vendor."
awk -v s="$swappiness" '
    $0 == "    write /proc/sys/vm/swappiness 60" {
        print "    # HYOS990-RECLAIM: swappiness as the stock Samsung sswap (the vendor wrote 60 over the HyperOS 100);"
        print "    # watermark_scale_factor comes from vendor.watermark_scale_factor (system build.prop)."
        print "    write /proc/sys/vm/swappiness " s
        next
    }
    { print }' "$rc" > "$rc.new"
cat "$rc.new" > "$rc"; rm -f -- "$rc.new"
grep -q "^    write /proc/sys/vm/swappiness $swappiness\$" "$rc" || fail "rc edit failed."
