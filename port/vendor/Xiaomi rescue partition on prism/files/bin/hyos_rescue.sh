#!/vendor/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: prepares the Samsung prism partition as the Xiaomi /mnt/rescue (30/11/2026).
#
# No argument: run by init (init.exynos990.rc) right after "mount_all --early", before it mounts
# prism on /mnt/rescue. When the ext4 volume label at superblock offset 1144 is not "hyos_rescue"
# (Samsung CSC content, an old boot image or anything else), prism is formatted once as ext4 with
# that label. Otherwise nothing.
#
# "kernel-slot": run after the mount (01/12/2026). The ShitBootloader loader in the boot partition
# kexecs /mnt/rescue/hyos990-boot/boot_<slot>.img (port/system/Kernel slots for the ShitBootloader).
# The running slot's system carries its own image in /system/etc/hyos990/boot_slot.img; when the copy
# on prism is missing or different (first boot after a ROM ZIP, a manual flash), it is replaced.
t=/vendor/bin/toybox_vendor
if [ "$1" = kernel-slot ]; then
    src=/system/etc/hyos990/boot_slot.img
    [ -s $src ] || exit 0
    case $($t getprop ro.boot.slot_suffix) in _a) s=a ;; _b) s=b ;; *) exit 0 ;; esac
    dir=/mnt/rescue/hyos990-boot dst=/mnt/rescue/hyos990-boot/boot_$s.img
    $t grep -q ' /mnt/rescue ext4 ' /proc/mounts || exit 0
    $t cmp -s $src $dst && exit 0
    $t mkdir -p $dir && $t chmod 0700 $dir || exit 1
    $t cat $src > $dst.tmp && $t sync && $t mv $dst.tmp $dst && $t sync || { $t rm -f $dst.tmp; exit 1; }
    $t chmod 0600 $dst
    $t log -t hyos_rescue "kernel slot $s copied to prism"
    exit 0
fi
dev=/dev/block/by-name/prism
label=$($t dd if=$dev bs=1 skip=1144 count=11 2>/dev/null)
[ "$label" = hyos_rescue ] && exit 0
exec /system/bin/mke2fs -F -q -t ext4 -L hyos_rescue -E lazy_itable_init=1,lazy_journal_init=1 $dev
