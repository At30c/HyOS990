#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 (At30c): rebuilds the Xiaomi AospWifiResOverlay (target com.android.wifi.resources) with
# config_wifiSaeUpgradeOffloadEnabled=false, the AOSP default. The nezha sets it to true because its
# Qualcomm firmware picks SAE or PSK itself; with it the framework gives wpa_supplicant SAE+PSK
# ("Updating to KEY_MGMT SAE+PSK for seamless roaming", key_mgmt 0x402) and the Broadcom firmware
# of the Exynos 990 rejects the association (assoc_reject_status 56, status_code=1025) on every
# WPA3 or WPA2/WPA3 transition network. Only networks saved as plain WPA2 connected.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps

source_apk="$HYOS_PARTITION_DIR/overlay/AospWifiResOverlay.apk"
[[ -f $source_apk ]] || { echo "Error: Wi-Fi overlay missing: $source_apk" >&2; exit 1; }
work="$HYOS_BUILD_DIR/AospWifiResOverlay"
rm -rf -- "$work"
mkdir -p -- "$HYOS_BUILD_DIR"
apktool d -q -f -o "$work" "$source_apk"
bools="$work/res/values/bools.xml"
key='<bool name="config_wifiSaeUpgradeOffloadEnabled">'
grep -qF "${key}true</bool>" "$bools" || {
    echo "Error: ${key}true</bool> not found in the overlay; the donor changed." >&2; exit 1; }
sed -i "s|${key}true</bool>|${key}false</bool>|" "$bools"
grep -qF "${key}false</bool>" "$bools"
mkdir -p "$HYOS_OUTPUT_DIR/product/overlay"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/AospWifiResOverlay.apk" "$work"
