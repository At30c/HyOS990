#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: SELinux grants between the HyperOS system and the LineageOS vendor (30/11/2026).
# The rules (rules.cil) come from a full AVC sweep of one boot plus use of the device
# (docs/selinux-sweep-20261130.md); each one covers an object that exists (a property with a
# value, a sysfs node, a registered service). Appended to vendor_sepolicy.cil with the platform
# version of plat_sepolicy_vers.txt; every type it references must exist (platform types in
# plat_pub_versioned.cil or the system_ext/product mappings, vendor types in the vendor policy),
# so a vendor or system update that renames one fails here instead of at boot.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil pub=$sel/plat_pub_versioned.cil
[[ -f $cil && -f $pub ]] || fail 'vendor policy missing.'
grep -q 'HYOS990-SELINUX-ACCESS' "$cil" && fail 'rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
[[ $v =~ ^[0-9]+$ ]] || fail "unexpected platform policy version: $v"
maps=()
for m in "$HYOS_PORT_DIR/system_ext/etc/selinux/mapping/$v.cil" "$HYOS_PORT_DIR/product/etc/selinux/mapping/$v.cil"; do
    [[ -f $m ]] && maps+=("$m")
done
rules=$(sed "s/@V@/$v/g" "$HYOS_MODULE_DIR/rules.cil")
for t in $(grep -oE '^\(allow [a-z0-9_]+ [a-z0-9_]+' <<< "$rules" | awk '{print $2; print $3}' | sort -u); do
    case $t in domain|appdomain|hyos_sysfs_soc) continue ;; esac
    if [[ $t == *_$v ]]; then
        grep -qE "\((type|typeattribute) $t\)|\(typeattributeset $t " "$pub" "${maps[@]}" ||
            fail "platform type missing: $t"
    else
        grep -qE "\(type $t\)" "$cil" && continue
        # The sweep comes from the Exynos 990 vendor. Other platforms take the rules whose vendor
        # types exist; on the Exynos 990 a missing type is still an error.
        [[ ${HYOS_DEV_PLATFORM:-exynos990} != exynos990 ]] || fail "vendor type missing: $t"
        rules=$(grep -vE "^\(allow ($t |[a-z0-9_]+ $t )" <<< "$rules")
        printf -- '- vendor type %s missing, its rules are skipped\n' "$t" >&2
    fi
done
genfs="$HYOS_PORT_DIR/system/system/etc/selinux"
if grep -qE '^\(genfscon sysfs "/devices/soc0"' "$cil" "$genfs"/plat_sepolicy_genfs_*.cil 2>/dev/null; then
    fail 'a genfscon for /devices/soc0 already exists.'
fi
{
    echo '; HYOS990-SELINUX-ACCESS-BEGIN (port/vendor/HyperOS SELinux access on LineageOS)'
    grep -v '^;' <<< "$rules" | grep -v '^$'
    echo '; HYOS990-SELINUX-ACCESS-END'
} >> "$cil"
printf -- '- %d SELinux statements added\n' "$(grep -c '^(' <<< "$rules")" >&2
