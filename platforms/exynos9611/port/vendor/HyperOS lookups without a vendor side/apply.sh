#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: types and contexts for the HyperOS lookups the Exynos 9611 vendor has no side for (module.conf). A name
# that already has a context in any partition is an error: a second context would change what it resolves to, and
# a property context in two files makes init fail to build the property tree.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil pub=$sel/plat_pub_versioned.cil
sc=$sel/vendor_service_contexts hc=$sel/vendor_hwservice_contexts pc=$sel/vendor_property_contexts
[[ -f $cil && -f $pub && -f $sc && -f $hc && -f $pc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-ABSENT' "$cil" && fail 'rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
list() { grep -vE '^[[:space:]]*(#|$)' "$HYOS_MODULE_DIR/$1"; }
contexts() { # every contexts file of one kind in the port
    local kind=$1 f
    for f in "$HYOS_PORT_DIR/system/system/etc/selinux/plat_${kind}_contexts" \
             "$HYOS_PORT_DIR/system_ext/etc/selinux/system_ext_${kind}_contexts" \
             "$HYOS_PORT_DIR/product/etc/selinux/product_${kind}_contexts" \
             "$HYOS_PORT_DIR/odm/etc/selinux/odm_${kind}_contexts" "$sel/vendor_${kind}_contexts"; do
        [[ -f $f ]] && printf '%s\n' "$f"
    done
}
mapfile -t scf < <(contexts service); mapfile -t hcf < <(contexts hwservice); mapfile -t pcf < <(contexts property)
taken() { awk -v n="$1" '$1 == n { f = 1 } END { exit !f }' "${@:2}"; }
setters=()
while read -r p d; do
    [[ -n $d ]] || fail "set_properties.txt: no writer for $p"
    grep -q "[( ]${d}_$v[) ]" "$pub" || fail "platform type missing: ${d}_$v"
    setters+=("$p $d")
done < <(list set_properties.txt)
for s in $(list services.txt); do taken "$s" "${scf[@]}" && fail "service already has a context: $s"; done
for s in $(list hwservices.txt); do taken "$s" "${hcf[@]}" && fail "HIDL interface already has a context: $s"; done
for p in $(list properties.txt) $(list set_properties.txt | awk '{print $1}'); do
    taken "$p" "${pcf[@]}" && fail "property already has a context: $p"
done
grep -q "[( ]vendor_init_$v[) ]" "$pub" || fail "platform type missing: vendor_init_$v"
{
    echo '; HYOS990-ABSENT-BEGIN (platforms/exynos9611/port/vendor/HyperOS lookups without a vendor side)'
    for t in hyos_absent_service hyos_absent_hwservice hyos_absent_prop hyos_unused_prop; do
        printf '(type %s)\n(roletype object_r %s)\n' "$t" "$t"
    done
    echo '(typeattributeset service_manager_type (hyos_absent_service))'
    echo '(typeattributeset hwservice_manager_type (hyos_absent_hwservice))'
    for t in hyos_absent_prop hyos_unused_prop; do
        for a in property_type vendor_property_type vendor_public_property_type; do printf '(typeattributeset %s (%s))\n' "$a" "$t"; done
        printf '(allow domain %s (file (read getattr map open)))\n' "$t"
        printf '(allow vendor_init_%s %s (property_service (set)))\n' "$v" "$t"
    done
    echo '(dontaudit domain hyos_absent_service (service_manager (find)))'
    echo '(dontaudit domain hyos_absent_hwservice (hwservice_manager (find)))'
    printf '%s\n' "${setters[@]}" | awk '{print $2}' | sort -u | while read -r d; do
        printf '(allow %s_%s hyos_unused_prop (property_service (set)))\n' "$d" "$v"
    done
    echo '; HYOS990-ABSENT-END'
} >> "$cil"
for s in $(list services.txt); do printf '%s u:object_r:hyos_absent_service:s0\n' "$s"; done >> "$sc"
for s in $(list hwservices.txt); do printf '%s u:object_r:hyos_absent_hwservice:s0\n' "$s"; done >> "$hc"
{
    echo '# HyOS990: platforms/exynos9611/port/vendor/HyperOS lookups without a vendor side'
    for p in $(list properties.txt); do printf '%s u:object_r:hyos_absent_prop:s0 exact string\n' "$p"; done
    for p in $(list set_properties.txt | awk '{print $1}'); do printf '%s u:object_r:hyos_unused_prop:s0 exact string\n' "$p"; done
} >> "$pc"
printf -- '- %d services, %d HIDL interfaces, %d read and %d written properties labeled\n' \
    "$(list services.txt | wc -l)" "$(list hwservices.txt | wc -l)" "$(list properties.txt | wc -l)" "${#setters[@]}" >&2
