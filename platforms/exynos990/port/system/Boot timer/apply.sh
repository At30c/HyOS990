#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Reuses the type of the panic control interfaces, already writable by init.
set -Eeuo pipefail
policy="$HYOS_PARTITION_DIR/system/etc/selinux/plat_sepolicy.cil"
[[ -f $policy ]] || { printf 'Error: system SELinux policy missing.\n' >&2; exit 1; }
entry='(genfscon proc /hyos_boot_watchdog (u object_r proc_panic ((s0) (s0))))'
if ! grep -qxF "$entry" "$policy"; then
    if grep -q '/hyos_boot_watchdog' "$policy"; then
        printf 'Error: conflicting context for hyos_boot_watchdog.\n' >&2
        exit 1
    fi
    printf '\n%s\n' "$entry" >> "$policy"
fi
