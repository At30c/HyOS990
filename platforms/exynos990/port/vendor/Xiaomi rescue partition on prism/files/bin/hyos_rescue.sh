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
#
# "loader": run when the boot completes (02/12/2026, 0.2.5). Installs the ShitBootloader loader that
# the system carries (/system/etc/hyos990/loader.img) in the boot partition when boot holds anything
# else (a plain kernel from an OTA-updated install, an older loader). Only on a confirmed boot of the
# active slot (misc bootloader_control) whose kernel image is already on prism. Order: a checked copy
# of the current boot partition on prism (boot_prev.img), a kernel trial for the ShitBootloader
# (/cache/shitbootloader/kernel_trial: if the next two boots of this slot through the new loader fail,
# the loader writes boot_prev.img back), then the write, read back and compared; a mismatch puts
# boot_prev.img back at once. A loader whose trial failed is not installed again (loader_tried keeps
# its SHA-256); the next system update with another loader tries again.
t=/vendor/bin/toybox_vendor
# The running slot from the kernel command line (toybox_vendor has no getprop): the HyOS990 kernel
# (plain boot, patch 0001) and the loader's kexec both put androidboot.slot_suffix there.
slot() {
    for w in $($t cat /proc/cmdline); do
        case $w in androidboot.slot_suffix=_a) echo a; return ;; androidboot.slot_suffix=_b) echo b; return ;; esac
    done
}
if [ "$1" = kernel-slot ]; then
    src=/system/etc/hyos990/boot_slot.img
    [ -s $src ] || exit 0
    s=$(slot); [ -n "$s" ] || exit 0
    dir=/mnt/rescue/hyos990-boot dst=/mnt/rescue/hyos990-boot/boot_$s.img
    $t grep -q ' /mnt/rescue ext4 ' /proc/mounts || exit 0
    $t cmp -s $src $dst && exit 0
    $t mkdir -p $dir && $t chmod 0700 $dir || exit 1
    $t cat $src > $dst.tmp && $t sync && $t mv $dst.tmp $dst && $t sync || { $t rm -f $dst.tmp; exit 1; }
    $t chmod 0600 $dst
    $t log -t hyos_rescue "kernel slot $s copied to prism"
    exit 0
fi
if [ "$1" = loader ]; then
    src=/system/etc/hyos990/loader.img slotimg=/system/etc/hyos990/boot_slot.img
    boot=/dev/block/by-name/boot misc=/dev/block/by-name/misc
    sbl=/cache/shitbootloader dir=/mnt/rescue/hyos990-boot
    say() { $t log -t hyos_rescue "loader: $*"; }
    [ -s $src ] && [ -s $slotimg ] || exit 0
    size=$($t stat -c %s $src)
    $t head -c "$size" $boot | $t cmp -s - $src && exit 0
    s=$(slot); [ -n "$s" ] || { say "no slot on the kernel command line; not installed"; exit 0; }
    $t grep -q ' /mnt/rescue ext4 ' /proc/mounts || { say "prism is not mounted; not installed"; exit 0; }
    $t grep -q ' /cache ' /proc/mounts || { say "cache is not mounted; not installed"; exit 0; }
    sum=$($t sha256sum $src); sum=${sum%% *}
    [ "$($t cat $sbl/loader_tried 2>/dev/null)" = "$sum" ] && { say "this loader failed its trial before; not installed again"; exit 0; }
    [ -e $sbl/kernel_trial ] && { say "a kernel trial is pending; not installed"; exit 0; }
    # bootloader_control (AOSP boot_control_private.h) at misc offset 2048: magic "BCAB" at +4, one
    # slot_metadata byte per slot from +12 (bits 0-3 priority, bit 7 successful_boot).
    [ "$($t od -An -tx1 -j2052 -N4 $misc | $t tr -d ' \n')" = 42434142 ] || { say "no boot control in misc; not installed"; exit 0; }
    a=$($t od -An -tu1 -j2060 -N1 $misc) b=$($t od -An -tu1 -j2062 -N1 $misc)
    if [ $s = a ]; then me=$a other=$b; else me=$b other=$a; fi
    [ $((me >> 7)) = 1 ] && [ $((me & 15)) -ge $((other & 15)) ] && [ $((me & 15)) -gt 0 ] ||
        { say "slot $s is not the confirmed active slot (misc $a $b); not installed"; exit 0; }
    $t cmp -s $slotimg $dir/boot_$s.img || { say "the kernel of slot $s is not on prism; not installed"; exit 1; }
    # 1. Checked copy of the current boot partition.
    $t cat $boot > $dir/boot_prev.img.tmp && $t sync && $t cmp -s $boot $dir/boot_prev.img.tmp &&
        $t mv $dir/boot_prev.img.tmp $dir/boot_prev.img && $t chmod 0600 $dir/boot_prev.img && $t sync ||
        { $t rm -f $dir/boot_prev.img.tmp; say "copy of the boot partition failed; not installed"; exit 1; }
    # 2. Kernel trial: the loader adds started=1 at its first kexec of this slot.
    $t mkdir -p $sbl && printf 'slot=_%s\nrestore=boot_prev.img\n' $s > $sbl/kernel_trial.tmp &&
        $t mv $sbl/kernel_trial.tmp $sbl/kernel_trial && echo "$sum" > $sbl/loader_tried && $t sync ||
        { $t rm -f $sbl/kernel_trial.tmp $sbl/kernel_trial; say "cannot write the kernel trial; not installed"; exit 1; }
    # 3. Write and check.
    $t dd if=$src of=$boot bs=1048576 conv=fsync 2>/dev/null; $t sync
    if $t head -c "$size" $boot | $t cmp -s - $src; then
        say "ShitBootloader loader installed in boot (sha256 $sum); kernel trial of slot _$s, previous boot in prism boot_prev.img"
        exit 0
    fi
    $t dd if=$dir/boot_prev.img of=$boot bs=1048576 conv=fsync 2>/dev/null; $t sync
    $t rm -f $sbl/kernel_trial
    if $t cmp -s $boot $dir/boot_prev.img; then
        say "the boot partition did not match the loader after the write; previous boot written back"
    else
        say "ERROR: the boot partition matches neither the loader nor the previous boot (prism boot_prev.img)"
    fi
    exit 1
fi
dev=/dev/block/by-name/@RESCUE_PARTITION@
label=$($t dd if=$dev bs=1 skip=1144 count=11 2>/dev/null)
[ "$label" = hyos_rescue ] && exit 0
exec /system/bin/mke2fs -F -q -t ext4 -L hyos_rescue -E lazy_itable_init=1,lazy_journal_init=1 $dev
