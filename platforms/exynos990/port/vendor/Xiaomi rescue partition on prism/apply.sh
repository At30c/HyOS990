#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Xiaomi rescue partition on the Samsung prism partition (30/11/2026).
#
# HyperOS keeps persistent logs on /mnt/rescue: the nezha vendor fstab mounts
# /dev/block/bootdevice/by-name/rescue (ext4) there in "on fs", and the system rc files then create
# update_engine_log, recovery, misight, mqsas, system_archives, system_optimize and pwlog
# (init.rc, init.miui.ext.rc, hypsys_system.rc). The S20+ has no rescue partition, so /mnt/rescue
# stayed a tmpfs directory labeled tmpfs, and update_engine, uncrypt, fsck, misight and hypsys_ssi
# were denied writing there. The Samsung prism partition (about 1 GB, CSC data used only by One UI)
# is free on HyOS990: the user decided to use it (ShitBootloader no longer keeps a boot slot there).
#
# - /vendor/bin/hyos_rescue.sh (files/, domain hyos_rescue): formats prism once as ext4 with the label
#   hyos_rescue when it does not carry that label yet; mke2fs runs in the platform e2fs domain;
# - init.exynos990.rc, right after "mount_all --early": runs the script, mounts prism on
#   /mnt/rescue (if it fails, /mnt/rescue stays the tmpfs directory as before) and restorecons it,
#   before the system "on post-fs" actions fill it;
# - the nezha file contexts of /mnt/rescue (cache_file, mqsas_data_file, data_log_misight_file,
#   update_engine_log_data_file).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
# Partition and its SELinux type: RESCUE_PARTITION and RESCUE_BLOCK_TYPE of platforms/<platform>/platform.conf.
part=${HYOS_PLAT_RESCUE_PARTITION:-} btype=${HYOS_PLAT_RESCUE_BLOCK_TYPE:-}
[[ $part =~ ^[a-z0-9_]+$ && $btype =~ ^[a-z0-9_]+$ ]] || fail "RESCUE_PARTITION and RESCUE_BLOCK_TYPE missing or invalid in platform.conf."
p=$HYOS_PARTITION_DIR
rc=$p/etc/init/init.exynos990.rc fc=$p/etc/selinux/vendor_file_contexts
sel=$p/etc/selinux cil=$p/etc/selinux/vendor_sepolicy.cil
[[ -f $rc && -f $fc && -f $cil ]] || fail 'init.exynos990.rc, vendor_file_contexts or vendor_sepolicy.cil missing.'
grep -q 'HYOS990-RESCUE' "$rc" "$cil" && fail 'rescue rules already present (applied twice?)'
grep -q '/mnt/rescue' "$p"/etc/fstab.* && fail 'a vendor fstab already mounts /mnt/rescue.'
grep -qE "^/dev/block/platform/\\.\\+/by-name/$part\\s+u:object_r:$btype:s0" "$fc" ||
    fail "$part is not labeled $btype in the vendor."
grep -q "/by-name/$part\b" "$p"/etc/fstab.* && fail "the vendor fstab already uses $part."
n=$(grep -c '^    mount_all /vendor/etc/fstab.${ro.hardware} --early$' "$rc")
[[ $n == 1 ]] || fail "expected one 'mount_all ... --early' in init.exynos990.rc, found $n."
[[ -f $p/bin/toybox_vendor ]] || fail '/vendor/bin/toybox_vendor missing.'
[[ -f $HYOS_PORT_DIR/system/system/bin/mke2fs ]] || fail '/system/bin/mke2fs missing.'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init block_device e2fs e2fs_exec vendor_shell_exec vendor_toolbox_exec null_device logd logdw_socket \
    postinstall tmpfs cache_file system_file exported_default_prop properties_device proc labeledfs \
    boot_block_device misc_block_device proc_cmdline; do
    grep -qE "\((type|typeattribute) ${t}_$v\)" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
sysfc="$HYOS_PORT_DIR/system/system/etc/selinux/plat_file_contexts"
for t in cache_file data_log_misight_file update_engine_log_data_file mqsas_data_file; do
    grep -q "u:object_r:$t:s0" "$sysfc" "$HYOS_PORT_DIR"/system_ext/etc/selinux/system_ext_file_contexts 2>/dev/null ||
        fail "file type unknown to this policy: $t"
done

[[ -f $p/bin/hyos_rescue.sh ]] || fail "files/bin/hyos_rescue.sh was not copied."
# files/bin/hyos_rescue.sh carries @RESCUE_PARTITION@ in place of the partition name.
sed -i "s|@RESCUE_PARTITION@|$part|g" "$p/bin/hyos_rescue.sh"
grep -q '@RESCUE_' "$p/bin/hyos_rescue.sh" && fail 'placeholder left in hyos_rescue.sh.'
awk -v part="$part" '
    { print }
    $0 == "    mount_all /vendor/etc/fstab.${ro.hardware} --early" {
        print "    # HYOS990-RESCUE: Xiaomi /mnt/rescue on the Samsung " part " partition."
        print "    exec u:r:hyos_rescue:s0 root root -- /vendor/bin/hyos_rescue.sh"
        print "    mount ext4 /dev/block/by-name/" part " /mnt/rescue noatime nosuid nodev noauto_da_alloc"
        print "    restorecon /mnt/rescue"
        print "    # HYOS990-RESCUE: the running slot kernel image for the ShitBootloader loader."
        print "    restorecon_recursive /mnt/rescue/hyos990-boot"
        print "    exec u:r:hyos_rescue:s0 root root -- /vendor/bin/hyos_rescue.sh kernel-slot"
    }' "$rc" > "$rc.new"
cat "$rc.new" > "$rc"; rm -f -- "$rc.new"
grep -q "mount ext4 /dev/block/by-name/$part /mnt/rescue" "$rc" || fail 'rc edit failed.'
cat >> "$rc" <<'RC'

# HYOS990-RESCUE: install the ShitBootloader loader of this system in the boot partition once the boot
# completes (hyos_rescue.sh loader: confirmed active slot, checked backup on prism, kernel trial).
# Group cache: /cache is system:cache 0770 and the domain has no dac_override (0.2.5 device test).
on property:sys.boot_completed=1
    exec_background u:r:hyos_rescue:s0 root cache -- /vendor/bin/hyos_rescue.sh loader
RC

sed "s/@V@/$v/g; s/@RB@/$btype/g" >> "$cil" <<'CIL'
; HYOS990-RESCUE-BEGIN (port/vendor/Xiaomi rescue partition on prism)
(type hyos_rescue)
(roletype object_r hyos_rescue)
(type hyos_rescue_exec)
(roletype object_r hyos_rescue_exec)
(typeattributeset domain (hyos_rescue))
(typeattributeset file_type (hyos_rescue_exec))
(typeattributeset exec_type (hyos_rescue_exec))
(typeattributeset vendor_file_type (hyos_rescue_exec))
(allow init_@V@ hyos_rescue_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_rescue (process (transition)))
(allow init_@V@ hyos_rescue (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_rescue (process (noatsecure)))
(allow hyos_rescue hyos_rescue_exec (file (read getattr map execute open entrypoint)))
(allow hyos_rescue vendor_shell_exec_@V@ (file (read getattr map execute open)))
(allow hyos_rescue vendor_toolbox_exec_@V@ (file (read getattr map execute execute_no_trans open)))
(allow hyos_rescue block_device_@V@ (dir (search getattr)))
(allow hyos_rescue block_device_@V@ (lnk_file (read getattr)))
(allow hyos_rescue @RB@ (blk_file (read getattr open ioctl lock)))
(allow hyos_rescue null_device_@V@ (chr_file (read write getattr open ioctl append)))
(allow hyos_rescue logdw_socket_@V@ (sock_file (write)))
(allow hyos_rescue logd_@V@ (unix_dgram_socket (sendto)))
(allow hyos_rescue e2fs_exec_@V@ (file (read getattr map execute open)))
(allow hyos_rescue e2fs_@V@ (process (transition)))
(allow e2fs_@V@ e2fs_exec_@V@ (file (read getattr map execute open entrypoint)))
(allow e2fs_@V@ hyos_rescue (fd (use)))
(allow e2fs_@V@ hyos_rescue (process (sigchld)))
; The result of a typetransition must be a type: e2fs_@V@ is a versioned attribute.
(typetransition hyos_rescue e2fs_exec_@V@ process e2fs)
; Seen on the first boot of 0.2.2: transition bookkeeping and BLKPBSZGET (0x127b) from mke2fs.
(allow hyos_rescue e2fs (process (siginh rlimitinh)))
(dontaudit hyos_rescue e2fs (process (noatsecure)))
(allowx e2fs @RB@ (ioctl blk_file (0x127b)))
(allow e2fs_@V@ @RB@ (blk_file (ioctl read write getattr lock append map open)))
(allow init_@V@ @RB@ (blk_file (read write getattr open ioctl)))
; Kernel slot images for the ShitBootloader loader (01/12/2026): /mnt/rescue/hyos990-boot, written by
; hyos_rescue (copy of the running slot, "kernel-slot") and by the A/B OTA postinstall
; (port/system/Kernel slots for the ShitBootloader).
(type hyos_kernel_slot_file)
(roletype object_r hyos_kernel_slot_file)
(typeattributeset file_type (hyos_kernel_slot_file))
(allow hyos_kernel_slot_file labeledfs_@V@ (filesystem (associate)))
(typetransition hyos_rescue cache_file_@V@ dir "hyos990-boot" hyos_kernel_slot_file)
(typetransition postinstall_@V@ cache_file_@V@ dir "hyos990-boot" hyos_kernel_slot_file)
(allow hyos_rescue system_file_@V@ (dir (search getattr)))
(allow hyos_rescue system_file_@V@ (file (read getattr open map)))
(allow hyos_rescue exported_default_prop_@V@ (file (read getattr open map)))
(allow hyos_rescue properties_device_@V@ (dir (search getattr)))
(allow hyos_rescue proc_@V@ (lnk_file (read getattr)))
(allow hyos_rescue tmpfs_@V@ (dir (search getattr)))
(allow hyos_rescue cache_file_@V@ (dir (search getattr write add_name)))
(allow hyos_rescue hyos_kernel_slot_file (dir (create search getattr setattr read open write add_name remove_name)))
(allow hyos_rescue hyos_kernel_slot_file (file (create read write getattr setattr open append rename unlink)))
(allow postinstall_@V@ tmpfs_@V@ (dir (search getattr)))
(allow postinstall_@V@ cache_file_@V@ (dir (search getattr write add_name)))
(allow postinstall_@V@ hyos_kernel_slot_file (dir (create search getattr setattr read open write add_name remove_name)))
(allow postinstall_@V@ hyos_kernel_slot_file (file (create read write getattr setattr open append rename unlink)))
; ShitBootloader loader install (hyos_rescue.sh loader, 02/12/2026, 0.2.5): slot from /proc/cmdline,
; bootloader_control from misc (read only), backup of boot on prism, kernel trial and loader_tried in
; /cache/shitbootloader, and the write of the boot partition. misc is read by a vendor domain against
; an AOSP neverallow: init compiles the split policy with neverallow checks off (secilc -N), as for
; the other rules of this port.
(allow hyos_rescue proc_cmdline_@V@ (file (read getattr open)))
(allow hyos_rescue misc_block_device_@V@ (blk_file (read getattr open)))
(allow hyos_rescue boot_block_device_@V@ (blk_file (read write getattr open)))
(allow hyos_rescue cache_file_@V@ (dir (create search getattr read open write add_name remove_name)))
(allow hyos_rescue cache_file_@V@ (file (create read write getattr setattr open append rename unlink)))
; HYOS990-RESCUE-END
CIL
printf '/vendor/bin/hyos_rescue\\.sh u:object_r:hyos_rescue_exec:s0\n' >> "$fc"
cat >> "$fc" <<'FC'
# HyOS990: Xiaomi rescue directory on prism (port/vendor/Xiaomi rescue partition on prism), from nezha.
/mnt/rescue(/.*)?                       u:object_r:cache_file:s0
/mnt/rescue/mqsas(/.*)?                 u:object_r:mqsas_data_file:s0
/mnt/rescue/misight(/.*)?               u:object_r:data_log_misight_file:s0
/mnt/rescue/update_engine_log(/.*)?     u:object_r:update_engine_log_data_file:s0
/mnt/rescue/hyos990-boot(/.*)?          u:object_r:hyos_kernel_slot_file:s0
FC
printf -- '- /mnt/rescue on prism (formatted once, label hyos_rescue).\n' >&2
