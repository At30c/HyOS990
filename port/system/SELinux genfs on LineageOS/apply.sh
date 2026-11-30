#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS vendor base: init adds system/etc/selinux/plat_sepolicy_genfs_<genfs_labels_version>.cil
# to the on-device secilc build. The HyperOS 202604 file labels /class/powercap and
# /devices/virtual/powercap as sysfs_powercap, while the LineageOS vendor labels them
# sysfs_thermal; secilc stops with "Found conflicting genfscon rules" and init calls
# InitFatalReboot (26/11/2026, out/logs/lineage-boot-20261126T2350). LineageOS ships its system
# together with that vendor, so the vendor/odm labels win: every platform genfs file loses the
# genfscon entries (same filesystem and path) that vendor or odm already define.
set -Eeuo pipefail
export LC_ALL=C
fs=$HYOS_PORT_DIR
selinux="$fs/system/system/etc/selinux"
shopt -s nullglob
genfs=("$selinux"/plat_sepolicy_genfs_*.cil)
own=("$fs"/vendor/etc/selinux/*.cil "$fs"/odm/etc/selinux/*.cil)
shopt -u nullglob
(( ${#genfs[@]} )) || { echo 'No plat_sepolicy_genfs_*.cil in system; nothing to do.' >&2; exit 0; }
(( ${#own[@]} )) || { echo 'Error: no vendor/odm CIL in the port.' >&2; exit 1; }
keys=$(mktemp "$HYOS_BUILD_DIR/genfs.XXXXXX")
trap 'rm -f -- "$keys" "$keys".*' EXIT
grep -hoE '^\(genfscon [^ ]+ "[^"]+"' "${own[@]}" | sort -u > "$keys"
for file in "${genfs[@]}"; do
    awk -v keys="$keys" '
        BEGIN { while ((getline line < keys) > 0) drop[line] = 1 }
        match($0, /^\(genfscon [^ ]+ "[^"]+"/) && (substr($0, 1, RLENGTH) in drop) { removed++; next }
        { print }
        END { if (removed) printf "%d rule(s) dropped\n", removed > "/dev/stderr" }
    ' "$file" > "$keys.out"
    if ! cmp -s "$keys.out" "$file"; then
        echo "${file#"$fs"/}:" >&2
        # Keeps mode, owner and path; the port records the change and the metadata.
        cat "$keys.out" > "$file"
    fi
done
