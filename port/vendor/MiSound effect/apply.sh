#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Points the misoundfx effect (5b8e36a5-...), which vendor/HyperOS Dolby control declares in its
# libswdap_hyos.so wrapper as a neutral effect, to the HyOS990 MiSound effect library
# (libmisoundfx_hyos.so, built by compile.sh). The parameters are saved in /data/vendor/hyos_dolby,
# the directory, rc and SELinux type (hyos_dolby_data_file, read and written by hal_audio_default)
# of that module. Then the property contexts and rules of the MiSound app's properties (below).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
f="$HYOS_PARTITION_DIR/etc/audio_effects.xml"
[[ -f $f ]] || fail "$f missing"
grep -q 'libmisoundfx_hyos' "$f" && fail "$f already has the MiSound effect (applied twice?)"
misound='<effect name="misoundfx" library="dap" uuid="5b8e36a5-144a-4c38-b1d7-0002a5d5c51b"/>'
dap='<library name="dap" path="libswdap_hyos.so"/>'
[[ $(grep -cF "$misound" "$f") == 1 ]] || fail 'misoundfx entry of vendor/HyperOS Dolby control missing'
[[ $(grep -cF "$dap" "$f") == 1 ]] || fail 'libswdap_hyos.so library of vendor/HyperOS Dolby control missing'
grep -q 'hyos_dolby' "$HYOS_PARTITION_DIR/etc/selinux/vendor_file_contexts" || \
    fail 'state directory context of vendor/HyperOS Dolby control missing'
tmp=$(mktemp)
awk -v misound="$misound" -v dap="$dap" '
index($0, dap) {
    print
    ind = substr($0, 1, index($0, "<") - 1)
    print ind "<library name=\"misound_hyos\" path=\"libmisoundfx_hyos.so\"/>"
    next
}
index($0, misound) { sub(/library="dap"/, "library=\"misound_hyos\"") }
{ print }
' "$f" > "$tmp"
[[ $(grep -c '<library name="misound_hyos" path="libmisoundfx_hyos.so"/>' "$tmp") == 1 && \
   $(grep -c '<effect name="misoundfx" library="misound_hyos" uuid="5b8e36a5-144a-4c38-b1d7-0002a5d5c51b"/>' "$tmp") == 1 && \
   $(grep -c 'uuid="5b8e36a5-144a-4c38-b1d7-0002a5d5c51b"' "$tmp") == 1 ]] || \
    { rm -f "$tmp"; fail 'audio_effects.xml not rewritten as expected'; }
cat "$tmp" > "$f"
rm -f "$tmp"

# The MiSound app's feature properties (props.txt) and the surround switch the effect publishes
# (persist.vendor.audio.3dsurround.enable, src/misound_hyos.c) were vendor_default_prop, which the
# app (platform_app) cannot read (22/12/2026: no Bluetooth effects, SoundID or surround; the switch
# went back to off). The fixed ones take build_vendor_prop, readable by every domain; the switch
# takes its own public vendor property type, set by the effects HAL (hal_audio_default) and read by
# the app and the framework (MiEffectUtils.get3dSurroundStatus), like Xiaomi's vendor_audio_prop.
here=${HYOS_MODULE_DIR:?}
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil pc=$sel/vendor_property_contexts
[[ -f $cil && -f $pc ]] || fail 'vendor policy or property contexts missing.'
grep -q 'HYOS990-MISOUND' "$cil" && fail 'MiSound property rules already present (applied twice?)'
grep -Eq '\(type hyos_misound_prop\)' "$cil" && fail 'hyos_misound_prop already declared in the vendor.'
grep -Eq '\(type hal_audio_default\)' "$cil" || fail 'hal_audio_default domain missing from the vendor policy'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
# The MiSound app runs in platform_app_36, the Android 17 domain of platform apps targeting SDK 36.
readers=(platform_app platform_app_36 priv_app priv_app_36 system_app system_server)
for t in "${readers[@]}"; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
t=hyos_misound_prop
{
    echo '; HYOS990-MISOUND-BEGIN (port/vendor/MiSound effect)'
    printf '(type %s)\n(roletype object_r %s)\n' "$t" "$t"
    for a in property_type vendor_property_type vendor_public_property_type; do
        printf '(typeattributeset %s (%s))\n' "$a" "$t"
    done
    printf '(allow hal_audio_default %s (file (read getattr map open)))\n' "$t"
    printf '(allow hal_audio_default %s (property_service (set)))\n' "$t"
    for d in "${readers[@]/%/_$v}"; do
        printf '(allow %s %s (file (read getattr map open)))\n' "$d" "$t"
    done
    echo '; HYOS990-MISOUND-END'
} >> "$cil"
while read -r key _; do
    [[ -z $key || $key == '#'* ]] && continue
    awk -v k="$key" '$1 == k { f = 1 } END { exit !f }' "$pc" && fail "property context already present: $key"
done < "$here/property_contexts.txt"
grep -v '^#' "$here/property_contexts.txt" >> "$pc"
