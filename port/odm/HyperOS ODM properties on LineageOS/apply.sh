#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS vendor base: init loads odm/etc/build.prop as vendor_init, which may only set vendor
# property types. The HyperOS ODM properties copied by "HyperOS ODM properties" include 31 whose
# context is a platform type (exported_system_prop, system_prop, default_prop, nfc_prop), refused
# at boot with "Do not have permissions to set" (26/11/2026, out/logs/lineage-boot-20261127T0027).
# Those lines move to product/etc/build.prop, which init loads (as init) after odm, so the value
# still wins. The identification keys (ro.product.odm.*, ro.odm.*, ro.build.*) stay in the ODM; a name
# without any matching context is default_prop, as in Android.
set -Eeuo pipefail
export LC_ALL=C
fs=$HYOS_PORT_DIR
odm=$fs/odm/etc/build.prop product=$fs/product/etc/build.prop
[[ -f $odm && -f $product ]] || { echo 'Error: odm or product build.prop missing.' >&2; exit 1; }
contexts=()
for f in system/system/etc/selinux/plat_property_contexts system_ext/etc/selinux/system_ext_property_contexts \
         product/etc/selinux/product_property_contexts vendor/etc/selinux/vendor_property_contexts \
         odm/etc/selinux/odm_property_contexts; do
    [[ -f $fs/$f ]] && contexts+=("$fs/$f")
done
(( ${#contexts[@]} )) || { echo 'Error: no property_contexts in the port.' >&2; exit 1; }
moved=$(mktemp "$HYOS_BUILD_DIR/odm-props.XXXXXX")
trap 'rm -f -- "$moved" "$moved".*' EXIT
# Longest prefix wins; an "exact" entry only matches the whole name (property_info_serializer).
awk -v moved="$moved" -v out="$moved.odm" '
    FNR == 1 { file++ }
    file < ARGC - 1 {
        if ($0 ~ /^[[:space:]]*(#|$)/) next
        split($2, c, ":"); type = c[3]
        if ($3 == "exact") exact[$1] = type; else prefix[$1] = type
        next
    }
    {
        line = $0
        if (line ~ /^[[:space:]]*(#|$)/ || index(line, "=") == 0 || line ~ /^import /) { print line > out; next }
        name = substr(line, 1, index(line, "=") - 1)
        gsub(/[[:space:]]/, "", name)
        if (name ~ /^ro\.(product\.odm|odm|build)\./) { print line > out; next }
        if (name in exact) type = exact[name]
        else {
            type = "default_prop"; best = -1
            for (p in prefix) if (length(p) > best && substr(name, 1, length(p)) == p) { best = length(p); type = prefix[p] }
        }
        if (type ~ /^(exported_system_prop|system_prop|default_prop|nfc_prop)$/) print line > moved
        else print line > out
    }
' "${contexts[@]}" "$odm"
count=$(grep -c '' "$moved" || true)
(( count )) || { echo 'No ODM property needs moving.'; exit 0; }
cat "$moved.odm" > "$odm"
{ printf '\n# HyOS990: HyperOS ODM properties that vendor_init may not set (LineageOS vendor base)\n'
  cat "$moved"; } >> "$product"
echo "$count ODM properties moved to product/etc/build.prop."
