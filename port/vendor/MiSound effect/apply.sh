#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Points the misoundfx effect (5b8e36a5-...), which vendor/HyperOS Dolby control declares in its
# libswdap_hyos.so wrapper as a neutral effect, to the HyOS990 MiSound effect library
# (libmisoundfx_hyos.so, built by compile.sh). The parameters are saved in /data/vendor/hyos_dolby,
# the directory, rc and SELinux type (hyos_dolby_data_file, read and written by hal_audio_default)
# of that module.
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
