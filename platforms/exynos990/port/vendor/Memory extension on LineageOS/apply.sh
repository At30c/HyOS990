#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The HyperOS memory extension (system_ext system_perf_init, "Extm Version 4.0") sets up zram
# with a loop backing file and works on the S20+ (27/11/2026: "Adding 8388604k swap on
# /dev/block/zram0"), but the LineageOS vendor labels differ from nezha's: /dev/block/zram0 is
# zram_device (nezha: swap_block_device, fully allowed) and /proc/sys/vm/swappiness is the
# vendor proc_swappiness. Denied then: write swappiness, getattr/ioctl on zram0 (mkswap retry),
# sys_nice and setsched on the kernel threads it boosts. The rules go into the vendor policy,
# which owns proc_swappiness; system_perf_init and zram_device come from the system_ext policy
# of the same compiled set.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil
[[ -f $cil ]] || fail 'vendor policy missing.'
grep -q 'HYOS990-EXTM' "$cil" && fail 'memory extension rules already present (applied twice?)'
grep -Eq '\(type proc_swappiness\)' "$cil" || fail 'vendor type missing: proc_swappiness'
se="${HYOS_PORT_DIR:-$HYOS_PARTITION_DIR/..}/system_ext/etc/selinux/system_ext_sepolicy.cil"
if [[ -f $se ]]; then
    for t in system_perf_init zram_device; do
        grep -Eq "\(type $t\)" "$se" || fail "system_ext type missing: $t"
    done
fi
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
grep -q "[( ]kernel_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: kernel_$v"
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-EXTM-BEGIN (port/vendor/Memory extension on LineageOS)
(allow system_perf_init proc_swappiness (file (read write open getattr)))
(allow system_perf_init zram_device (blk_file (ioctl read write getattr open)))
(allow system_perf_init self (capability (sys_nice)))
(allow system_perf_init kernel_@V@ (process (setsched)))
; HYOS990-EXTM-END
CIL
