#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS vendor base (29/11/2026): the HyperOS display/refresh-rate properties
# (ro.vendor.fps.switch.default, persist.vendor.dfps.level, ro.vendor.mi_sf.*...) stayed
# vendor_default_prop, which system_server may not read ("avc: denied { read } ...
# scontext=u:r:system_server:s0 tcontext=u:object_r:vendor_default_prop:s0"). Then
# DisplayFeatureManagerService reads ro.vendor.fps.switch.default as false and, at boot completed,
# sends SurfaceFlinger transaction 31037 (MiSurfaceFlingerImpl::enableSmartDfps) with the
# default fps; that sets the "mode override by MisfDebugEnhance" flag and SurfaceFlinger ignores
# every DisplayManager policy afterwards, so the panel stays at 1440x3200 60 Hz whatever the
# resolution and refresh rate chosen in Settings. Same as the HyperOS donor: the Xiaomi type
# vendor_displayfeature_prop (public vendor property) with the donor's contexts and grants,
# limited to the domains of this policy.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
here=${HYOS_MODULE_DIR:?}
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil pc=$sel/vendor_property_contexts
[[ -f $cil && -f $pc ]] || fail 'vendor policy or property contexts missing.'
grep -q 'HYOS990-DFPROP' "$cil" && fail 'display feature property rules already present (applied twice?)'
grep -Eq '\(type vendor_displayfeature_prop\)' "$cil" && fail 'vendor_displayfeature_prop already declared in the vendor.'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
readers=(system_server platform_app priv_app system_app surfaceflinger shell)
for t in vendor_init "${readers[@]}"; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
setters=(hal_graphics_composer_default hyos_displayfeature)
for t in "${setters[@]}" mediacodec hal_light_default; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor domain missing: $t"
done
t=vendor_displayfeature_prop
{
    echo '; HYOS990-DFPROP-BEGIN (port/vendor/Display feature properties on LineageOS)'
    printf '(type %s)\n(roletype object_r %s)\n' "$t" "$t"
    for a in property_type vendor_property_type vendor_public_property_type; do
        printf '(typeattributeset %s (%s))\n' "$a" "$t"
    done
    for d in "vendor_init_$v" "${setters[@]}"; do
        printf '(allow %s %s (file (read getattr map open)))\n(allow %s %s (property_service (set)))\n' "$d" "$t" "$d" "$t"
    done
    for d in mediacodec hal_light_default "${readers[@]/%/_$v}"; do
        printf '(allow %s %s (file (read getattr map open)))\n' "$d" "$t"
    done
    echo '; HYOS990-DFPROP-END'
} >> "$cil"
while read -r key _; do
    [[ -z $key || $key == '#'* ]] && continue
    awk -v k="$key" '$1 == k { f = 1 } END { exit !f }' "$pc" && fail "property context already present: $key"
done < "$here/property_contexts.txt"
grep -v '^#' "$here/property_contexts.txt" >> "$pc"
