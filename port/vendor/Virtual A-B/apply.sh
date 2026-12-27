#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Virtual A/B on the vendor: rewrites the fstab for slots. The boot control HAL comes from the
# bootctl/ part of vendor/LineageOS (every LineageOS component lives in that single module). The
# packager sees slotselect and builds the _a layout and hyos.ab=1.
set -Eeuo pipefail
vendor=$HYOS_PARTITION_DIR
[[ -x $vendor/bin/hw/android.hardware.boot-service.default ]] || {
    echo 'Error: boot control HAL missing; vendor/LineageOS (bootctl/) must run first.' >&2; exit 1;
}

# fstab: slotselect on every logical partition. The AVB flags go away: with a slot suffix the
# first stage looks for vbmeta_a, which does not exist on the S20+; the Samsung vbmeta already
# goes with verification disabled (flags=3).
fstab="$vendor/etc/${HYOS_PLAT_VENDOR_FSTAB:?VENDOR_FSTAB missing from platform.conf}"
[[ -f $fstab ]] || { echo "Error: fstab missing: $fstab" >&2; exit 1; }
awk 'BEGIN { OFS = "\t" }
    /^[[:space:]]*(#|$)/ || NF < 5 { print; next }
    {
        n = split($5, flags, ","); out = ""
        for (i = 1; i <= n; i++) {
            if (flags[i] == "avb" || flags[i] ~ /^avb=/ || flags[i] ~ /^avb_keys=/ || flags[i] == "slotselect") continue
            out = out (out == "" ? "" : ",") flags[i]
        }
        if ((","$5",") ~ /,logical,/) out = out ",slotselect"
        $5 = out; print
    }' "$fstab" > "$fstab.new"
mv -- "$fstab.new" "$fstab"
grep -Eq '(^|[[:space:],])avb([=,[:space:]]|$)' "$fstab" && { echo 'Error: AVB flags left in the fstab.' >&2; exit 1; }
logical=$(awk '!/^[[:space:]]*#/ && (","$5",") ~ /,logical,/' "$fstab" | wc -l)
selected=$(awk '!/^[[:space:]]*#/ && (","$5",") ~ /,logical,/ && (","$5",") ~ /,slotselect,/' "$fstab" | wc -l)
(( logical > 0 && logical == selected )) || { echo 'Error: logical fstab entries without slotselect.' >&2; exit 1; }
echo "Virtual A/B: $logical logical fstab entries with slotselect."

# Props: the A/B keys of the HyperOS donor vendor, as they are (the system is HyperOS).
donor="${HYOS_EXTRACT_HYPEROS:-}/fs/vendor/build.prop"
[[ -n ${HYOS_EXTRACT_HYPEROS:-} && -f $donor ]] || { echo "Error: HyperOS vendor build.prop missing: $donor" >&2; exit 1; }
# Last value of a repeated key (a MediaTek split build such as rodin lists them twice).
mapfile -t ab_props < <(grep -E '^ro\.(build\.ab_update|virtual_ab\.[A-Za-z0-9_.]+)=' "$donor" | tac | awk -F= '!seen[$1]++' | tac)
(( ${#ab_props[@]} > 0 )) || { echo 'Error: no A/B props in the HyperOS vendor.' >&2; exit 1; }
# The HyOS990 kernels (LineageOS 4.19 and 4.14) have no io_uring: snapuserd must not ask for it (the nezha vendor already
# says false, the mist one true; 21/12/2026).
for i in "${!ab_props[@]}"; do [[ ${ab_props[$i]} != ro.virtual_ab.io_uring.enabled=* ]] || ab_props[$i]=ro.virtual_ab.io_uring.enabled=false; done
prop="$vendor/build.prop"
[[ -f $prop ]] || { echo "Error: vendor build.prop missing: $prop" >&2; exit 1; }
grep -Ev '^(ro\.(build\.ab_update|virtual_ab\.[A-Za-z0-9_.]+)=|# HyOS990 Virtual A-B: A/B props of the HyperOS vendor$)' "$prop" > "$prop.new" || true
printf '%s\n' '# HyOS990 Virtual A-B: A/B props of the HyperOS vendor' "${ab_props[@]}" >> "$prop.new"
mv -- "$prop.new" "$prop"
echo "Virtual A/B: ${#ab_props[@]} A/B props from the HyperOS vendor."
