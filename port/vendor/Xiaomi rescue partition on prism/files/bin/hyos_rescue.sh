#!/vendor/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: prepares the Samsung prism partition as the Xiaomi /mnt/rescue (30/11/2026).
# Run by init (init.exynos990.rc, "on fs") before it mounts prism on /mnt/rescue. When the ext4
# volume label at superblock offset 1144 is not "hyos_rescue" (Samsung CSC content, an old boot
# image or anything else), prism is formatted once as ext4 with that label. Otherwise nothing.
dev=/dev/block/by-name/prism
label=$(/vendor/bin/toybox_vendor dd if=$dev bs=1 skip=1144 count=11 2>/dev/null)
[ "$label" = hyos_rescue ] && exit 0
exec /system/bin/mke2fs -F -q -t ext4 -L hyos_rescue -E lazy_itable_init=1,lazy_journal_init=1 $dev
