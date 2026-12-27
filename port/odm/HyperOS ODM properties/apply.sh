#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail

source_file="$HYOS_EXTRACT_HYPEROS/fs/odm/etc/build.prop"
target="$HYOS_PARTITION_DIR/etc/build.prop"
[[ -s $source_file && -f $target && ! -L $target ]] || {
    printf 'Error: HyperOS ODM or port build.prop missing.\n' >&2
    exit 1
}

temporary="$HYOS_BUILD_DIR/build.prop"
awk -F= '
    # The files imported per SKU and revision belong to the donor ODM.
    /^[[:space:]]*import[[:space:]]/ { next }
    /^[[:space:]]*(#|$)/ { print; next }
    NF < 2 { next }
    {
        key = tolower($1)
        value = tolower(substr($0, index($0, "=") + 1))
    }
    key ~ /(qcom|qualcomm|qti|netmgrd)/ || value ~ /(qcom|qualcomm|sm8850|sm8845|qca_cld)/ { next }
    # The Samsung Vendor remains responsible for the platform and the hardware.
    key ~ /^(ro\.soc\.|ro\.hardware\.|ro\.board\.|ro\.vendor\.build\.|ro\.product\.(first_api_level|property_source_order)$)/ { next }
    key ~ /^ro\.product\..*_for_attestation$/ || key == "ro.product.odm.cert" { next }
    key ~ /^(ro\.telephony\.default_network$|persist\.vendor\.(cne|dpm|radio)\.|ro\.vendor\.(radio|satellite)\.)/ { next }
    key ~ /^(ro\.vendor\.(nfc|se|sensor|proxcal|touch|audio|seaaudio|display|mi_sf|thermal)\.|persist\.vendor\.(sensor|touch|audio|display)\.|vendor\.(audio|display)\.)/ { next }
    key ~ /^(ro\.odm\.mm\.vibrator\.|sys\.haptic\.|persist\.vendor\.sys\.fp\.|persist\.sys\.miui_resolution$)/ { next }
    key ~ /^(ro\.vendor\.(qtvm|mitee)|vendor\.xiaomi\.(trustedvm|oemvm)|odm\.xiaomi\.security\.tee\.)/ { next }
    key ~ /^(persist\.vendor\.(battery|smart|thermal|accelerate\.charge|reverse\.quickcharge|high_temp_stop_charge|wlschg|night\.charge|doublentc)|ro\.miui\.support\.(aon|light)\.)/ { next }
    # Dolby Vision needs the Xiaomi DVS service (vendor.dolby.dvs), absent on the S20+; with
    # debug.media.video.dolby_vision_dvs_support=true SurfaceFlinger polled it in a loop
    # ("DolbyRenderer: Failed to get DVS Hal Service", ~26k lines in 6 min, 27/11/2026).
    key ~ /(dolby_vision|dolbyvision|dolby_capture|_dvs_|\.dvs\.)/ { next }
    key ~ /^(ro\.vendor\.kernel\.build$|ro\.gms\.dck\.|vendor\.wv\.oemcrypto\.|debug\.sf\.|ro\.vendor\.(camera|dynamiccamera|miface)\.|persist\.(vendor\.camera|sys\.miui\.camera))/ { next }
    { print }
' "$source_file" |
    # A MediaTek split build (rodin) repeats the identity in two blocks (HAL image, then device): keep the last
    # value of each key, the one init keeps.
    tac | awk -F= '/^[[:space:]]*(#|$)/ || !seen[$1]++' | tac > "$temporary"
grep -q '^ro\.odm\.build\.fingerprint=' "$temporary"
# A donor whose ODM imports its identity per SKU (mist: import /odm/etc/${ro.boot.project_name}_build.prop,
# a property the Xiaomi bootloader sets and S-Boot does not) is left with placeholders ("Redmi", "mist").
# platform.conf DONOR_ODM_SKU names the SKU file whose identity is written here instead (20/12/2026).
sku=${HYOS_PLAT_DONOR_ODM_SKU:-}
if [[ -n $sku ]]; then
    sku_file="$HYOS_EXTRACT_HYPEROS/fs/odm/etc/${sku}_build.prop"
    [[ -f $sku_file ]] || { printf 'Error: ODM SKU file missing: %s\n' "$sku_file" >&2; exit 1; }
    re='^ro\.product\.odm\.(brand|device|manufacturer|model|name|marketname)='
    [[ $(grep -cE "$re" "$sku_file") == 6 ]] || { printf 'Error: %s lacks the six ODM identity fields.\n' "$sku_file" >&2; exit 1; }
    grep -vE "$re" "$temporary" > "$temporary.sku"
    { printf '# ODM identity of the donor SKU %s (platform.conf DONOR_ODM_SKU)\n' "$sku"; grep -E "$re" "$sku_file"; } >> "$temporary.sku"
    mv -- "$temporary.sku" "$temporary"
fi
cat "$temporary" > "$target"
