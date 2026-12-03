#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# audio_effects.xml of the LineageOS 24.0 vendor: the Samsung DAX3 (lib64/soundfx/libswdap.so) is
# declared as library "dap" with the software effect 6ab06da4-... and no proxy; the effects HAL is
# 64-bit. The library is pointed to the libswdap_hyos.so wrapper, which also serves the Dolby proxy
# UUID (9d4921da-...) that MiSound uses, mapped to the software effect, and the neutral MiSound
# effect (5b8e36a5-..., the donor's misoundfx). (The Samsung vendor variant, audio_effects_sec.xml
# with the offload proxy, was removed on 29/11/2026.)
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
f="$HYOS_PARTITION_DIR/etc/audio_effects.xml"
[[ -f $f && -f $HYOS_PARTITION_DIR/lib64/soundfx/libswdap.so ]] || fail 'LineageOS DAX3 (audio_effects.xml, libswdap.so) missing'
grep -q 'libswdap_hyos' "$f" && fail "$f already has the wrapper (applied twice?)"
[[ $(grep -c '<library name="dap" path="libswdap.so"/>' "$f") == 1 ]] || fail 'unexpected dap library'
[[ $(grep -c '<effect name="dap" library="dap" uuid="6ab06da4-c516-4611-8166-452799218539"/>' "$f") == 1 ]] || \
    fail 'unexpected dap effect'
grep -q '9d4921da-8225-4f29-aefa-39537a04bcaa\|5b8e36a5-144a-4c38-b1d7-0002a5d5c51b' "$f" && fail 'Dolby proxy or MiSound UUID already declared'
tmp=$(mktemp)
awk '
{ sub(/<library name="dap" path="libswdap.so"\/>/, "<library name=\"dap\" path=\"libswdap_hyos.so\"/>") }
/<effect name="dap" library="dap" uuid="6ab06da4-c516-4611-8166-452799218539"\/>/ {
    print
    ind = substr($0, 1, index($0, "<") - 1)
    print ind "<!-- HyOS990: MiSound Dolby proxy UUID and neutral MiSound, in the libswdap_hyos.so wrapper -->"
    print ind "<effect name=\"misoundfx\" library=\"dap\" uuid=\"5b8e36a5-144a-4c38-b1d7-0002a5d5c51b\"/>"
    print ind "<effect name=\"dap_proxy\" library=\"dap\" uuid=\"9d4921da-8225-4f29-aefa-39537a04bcaa\"/>"
    next
}
{ print }
' "$f" > "$tmp"
[[ $(grep -c '<library name="dap" path="libswdap_hyos.so"/>' "$tmp") == 1 && $(grep -c 'uuid="9d4921da-8225-4f29-aefa-39537a04bcaa"' "$tmp") == 1 ]] || \
    { rm -f "$tmp"; fail 'audio_effects.xml not rewritten as expected'; }
cat "$tmp" > "$f"
rm -f "$tmp"
# The LineageOS vendor leaves these props as vendor_default_prop, which audioserver, the
# MiSound app and the shell may not read ("Access denied finding property", 27/11/2026);
# HyperOS labels ro.vendor.audio. with its own vendor_audio_prop. build_vendor_prop is the
# platform type for read-only vendor build properties: vendor_init sets it and every domain
# reads it (audio_config_prop left out com.miui.securitycenter, a system_app, 27/11/2026).
pc="$HYOS_PARTITION_DIR/etc/selinux/vendor_property_contexts"
[[ -f $pc ]] || fail "$pc missing"
grep -q "^ro\\.vendor\\.audio\\.dolby\\. \|^ro.vendor.audio.dolby. " "$pc" && fail 'Dolby property context already present'
printf '%s\n' 'ro.vendor.audio.dolby. u:object_r:build_vendor_prop:s0' \
    'ro.vendor.audio.soundfx.type u:object_r:build_vendor_prop:s0 exact string' >> "$pc"
