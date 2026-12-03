#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS vendor base (27/11/2026): the FOD properties declared by vendor/Samsung fingerprint on
# HyperOS (ro.hardware.fp.fod, persist.vendor.sys.fp.fod.location.X_Y/size, fp.vendor) stayed
# vendor_default_prop, which system_server, SystemUI and the Settings apps may not read, so the
# Xiaomi fingerprint code could not see the under-display sensor. Same as the HyperOS donor (and
# as the Samsung base, through vendor/HyperOS and Samsung contexts): the Xiaomi types
# vendor_fp_prop / vendor_fp_info_prop with the donor's grants, limited to the domains of this
# policy. ro.vendor.mi_sf.disable_mifod_flag (read by SurfaceFlinger) gets vendor_fp_prop too.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil pc=$sel/vendor_property_contexts
[[ -f $cil && -f $pc ]] || fail 'vendor policy or property contexts missing.'
grep -q 'HYOS990-FPPROP' "$cil" && fail 'fingerprint property rules already present (applied twice?)'
grep -Eq '\(type vendor_fp(_info)?_prop\)' "$cil" && fail 'vendor_fp_prop already declared in the vendor.'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
readers=(system_server platform_app priv_app system_app surfaceflinger shell nfc untrusted_app_29 untrusted_app_30)
for t in vendor_init "${readers[@]}"; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for t in hal_fingerprint_default hal_graphics_composer_default; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor domain missing: $t"
done
{
    echo '; HYOS990-FPPROP-BEGIN (port/vendor/Fingerprint properties on LineageOS)'
    for t in vendor_fp_prop vendor_fp_info_prop; do
        printf '(type %s)\n(roletype object_r %s)\n' "$t" "$t"
        for a in property_type vendor_property_type vendor_public_property_type; do
            printf '(typeattributeset %s (%s))\n' "$a" "$t"
        done
        for d in "vendor_init_$v" hal_fingerprint_default; do
            printf '(allow %s %s (file (read getattr map open)))\n(allow %s %s (property_service (set)))\n' "$d" "$t" "$d" "$t"
        done
    done
    for d in hal_graphics_composer_default "${readers[@]/%/_$v}"; do
        printf '(allow %s vendor_fp_prop (file (read getattr map open)))\n' "$d"
    done
    for d in "system_app_$v" "shell_$v"; do
        printf '(allow %s vendor_fp_info_prop (file (read getattr map open)))\n' "$d"
    done
    echo '; HYOS990-FPPROP-END'
} >> "$cil"
grep -qE '^(persist\.vendor\.sys\.fp\.|ro\.hardware\.fp\.)[[:space:]]' "$pc" && fail 'fingerprint property contexts already present.'
cat >> "$pc" <<'PC'
persist.vendor.sys.fp.    u:object_r:vendor_fp_prop:s0
ro.hardware.fp.           u:object_r:vendor_fp_prop:s0
persist.vendor.sys.fp.info    u:object_r:vendor_fp_info_prop:s0
persist.vendor.sys.fp.uid     u:object_r:vendor_fp_info_prop:s0
ro.vendor.mi_sf.disable_mifod_flag u:object_r:vendor_fp_prop:s0 exact bool
PC
