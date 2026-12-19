#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# /dev/xr_fbt (19/12/2026): libxqos opens it in system_server and in the apps. ueventd gives unknown
# nodes 0600 root and the generic device label. migt_dev is the type HyperOS gives to /dev/metis, its
# other scheduler node, with the same clients, so no new rule is needed. The driver itself refuses a
# request for another process without CAP_SYS_NICE.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ueventd="$HYOS_PARTITION_DIR/etc/ueventd.rc"
contexts="$HYOS_PARTITION_DIR/etc/selinux/vendor_file_contexts"
[[ -f $ueventd && -f $contexts ]] || fail 'ueventd.rc or vendor_file_contexts missing.'
grep -q '/dev/xr_fbt' "$ueventd" "$contexts" && fail '/dev/xr_fbt already configured (applied twice?)'
grep -q '^(type migt_dev)$' "${HYOS_PORT_DIR:?}/system_ext/etc/selinux/system_ext_sepolicy.cil" ||
    fail 'the HyperOS policy has no migt_dev type: check the label of /dev/xr_fbt again.'
printf '\n# HyOS990 xr_fbt driver (port/vendor/Xiaomi thread QoS device)\n/dev/xr_fbt 0666 system system\n' >> "$ueventd"
printf '/dev/xr_fbt    u:object_r:migt_dev:s0\n' >> "$contexts"
