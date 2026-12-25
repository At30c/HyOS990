#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_splash SELinux domain for /vendor/bin/hyos_up_param, with only what the service uses: the
# transition from init, its splash under /vendor/etc (vendor_configs_file), the up_param partition
# (up_param_block_device, reached through the /dev/block/by-name link; BLKGETSIZE64 needs ioctl), the
# backup in /mnt/rescue/hyos990-boot (hyos_kernel_slot_file of vendor/Xiaomi rescue partition on prism,
# under /mnt tmpfs and the /mnt/rescue cache_file) and the kernel log for its report (stdio_to_kmsg:
# the descriptor comes from init). The A/B OTA postinstall (system/bin/hyos_kernel_slot) writes the splash
# too: postinstall gets up_param through the same link (its prism rules come from the rescue module).
# Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
cil="$HYOS_PARTITION_DIR/etc/selinux/vendor_sepolicy.cil"
fc="$HYOS_PARTITION_DIR/etc/selinux/vendor_file_contexts"
[[ -f $cil && -f $fc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-SPLASH' "$cil" && fail 'hyos_splash rules already present (applied twice?)'
grep -Eq '\((type|typeattribute) hyos_splash(_exec)?\)' "$cil" && fail 'hyos_splash type already declared in the vendor.'
v=$(tr -d '[:space:]' < "$HYOS_PARTITION_DIR/etc/selinux/plat_sepolicy_vers.txt")
v=${v//./_}
for t in init vendor_configs_file block_device tmpfs cache_file kmsg_device postinstall; do
    grep -q "[( ]${t}_$v[) ]" "$HYOS_PARTITION_DIR/etc/selinux/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
grep -Eq '\(type up_param_block_device\)' "$cil" || fail 'up_param_block_device missing from the vendor policy.'
grep -Eq '\(type hyos_kernel_slot_file\)' "$cil" || fail 'hyos_kernel_slot_file missing (vendor/Xiaomi rescue partition on prism must come first).'
grep -Eq '^/dev/block/platform/[^ ]+/by-name/up_param[[:space:]]+u:object_r:up_param_block_device:s0' "$fc" ||
    fail 'up_param is not labeled up_param_block_device in the vendor.'
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-SPLASH-BEGIN (port/vendor/HyperOS splash logo, LineageOS vendor base)
(type hyos_splash)
(roletype object_r hyos_splash)
(type hyos_splash_exec)
(roletype object_r hyos_splash_exec)
(typeattributeset domain (hyos_splash))
(typeattributeset file_type (hyos_splash_exec))
(typeattributeset exec_type (hyos_splash_exec))
(typeattributeset vendor_file_type (hyos_splash_exec))
(allow init_@V@ hyos_splash_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_splash (process (transition)))
(allow init_@V@ hyos_splash (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_splash (process (noatsecure)))
(allow hyos_splash hyos_splash_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_splash_exec process hyos_splash)
(allow hyos_splash init_@V@ (fd (use)))
(allow hyos_splash kmsg_device_@V@ (chr_file (write getattr)))
(allow hyos_splash vendor_configs_file_@V@ (dir (search getattr)))
(allow hyos_splash vendor_configs_file_@V@ (file (read getattr open)))
(allow hyos_splash block_device_@V@ (dir (search getattr)))
(allow hyos_splash block_device_@V@ (lnk_file (read getattr)))
(allow hyos_splash up_param_block_device (blk_file (read write getattr open ioctl)))
(allow hyos_splash tmpfs_@V@ (dir (search getattr)))
(allow hyos_splash cache_file_@V@ (dir (search getattr)))
(allow hyos_splash hyos_kernel_slot_file (dir (search getattr write add_name remove_name)))
(allow hyos_splash hyos_kernel_slot_file (file (create read write getattr open rename)))
(allow postinstall_@V@ block_device_@V@ (dir (search getattr)))
(allow postinstall_@V@ block_device_@V@ (lnk_file (read getattr)))
(allow postinstall_@V@ up_param_block_device (blk_file (read write getattr open ioctl)))
; HYOS990-SPLASH-END
CIL
grep -q '^/vendor/bin/hyos_up_param ' "$fc" && fail '/vendor/bin/hyos_up_param context already present.'
printf '/vendor/bin/hyos_up_param u:object_r:hyos_splash_exec:s0\n' >> "$fc"
