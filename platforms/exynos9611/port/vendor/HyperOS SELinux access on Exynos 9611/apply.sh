#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: read grants of rules.cil appended to the vendor policy (same approach as
# port/vendor/HyperOS SELinux access on LineageOS). Each type is resolved to the vendor type or to the versioned public
# type of the platform (plat_pub_versioned, system_ext/product mappings); a rule with a missing type is skipped.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"; cil=$sel/vendor_sepolicy.cil pub=$sel/plat_pub_versioned.cil
[[ -f $cil && -f $pub ]] || fail 'vendor policy missing.'
grep -q 'HYOS990-SELINUX-9611' "$cil" && fail 'rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
sxt="$HYOS_PORT_DIR/system_ext/etc/selinux/system_ext_sepolicy.cil"
maps=(); for m in "$HYOS_PORT_DIR/system_ext/etc/selinux/mapping/$v.cil" "$HYOS_PORT_DIR/product/etc/selinux/mapping/$v.cil"; do [[ -f $m ]] && maps+=("$m"); done
resolve() { local t=$1
    [[ $t == appdomain || $t == domain ]] && { echo "$t"; return; }
    grep -qE "\((type|typeattribute) $t\)" "$cil" && { echo "$t"; return; }
    grep -qE "\((type|typeattribute) ${t}_$v\)|\(typeattributeset ${t}_$v " "$pub" "${maps[@]}" && { echo "${t}_$v"; return; }
    # 27/12/2026: unversioned types of the HyperOS system_ext policy (vendor_frc_prop, vendor_turbosched_prop...);
    # the device compiles the system_ext and vendor policies together.
    [[ -f $sxt ]] && grep -qE "^\(type $t\)$" "$sxt" && { echo "$t"; return; }
    return 1; }
out=() n=0
while IFS= read -r line; do
    [[ $line =~ ^\(allow\ ([a-z0-9_]+)\ ([a-z0-9_]+)\ (.*)$ ]] || continue
    if s=$(resolve "${BASH_REMATCH[1]}") && t=$(resolve "${BASH_REMATCH[2]}"); then out+=("(allow $s $t ${BASH_REMATCH[3]}"); else printf -- '- skipped (type missing): %s\n' "$line" >&2; n=$((n + 1)); fi
done < "$HYOS_MODULE_DIR/rules.cil"
{ echo '; HYOS990-SELINUX-9611-BEGIN (platforms/exynos9611/port/vendor/HyperOS SELinux access on Exynos 9611)'; printf '%s\n' "${out[@]}"; echo '; HYOS990-SELINUX-9611-END'; } >> "$cil"
printf -- '- %d SELinux read grants added, %d skipped\n' "${#out[@]}" "$n" >&2
