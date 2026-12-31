#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 (At30c): rebuilds the Xiaomi NetworkStackOverlay (com.android.networkstack.overlay.miui, target
# com.android.networkstack, overlayable NetworkStackConfig) without its captive portal URLs. The CN overlay of the
# nezha and amethyst donors points network validation at http(s)://connect.rom.miui.com/generate_204 and
# https://www.baidu.com, with v.qq.com, m.baidu.com and www.aliyun.com as fallbacks; from Brazil the HTTPS probes
# took 1.4 to 2.3 s on a good network (docs/field-check-20261230.md). NetworkMonitor prefers these resources to the
# captive_portal_* settings, so the URLs only change in the overlay. Without them NetworkStack falls back to the
# captive_portal_* settings and then to its own defaults (default_captive_portal_http_url
# http://connectivitycheck.gstatic.com/generate_204, https https://www.google.com/generate_204, fallbacks
# http://www.google.com/gen_204 and http://play.googleapis.com/generate_204). The rest of the overlay
# (config_dhcp_client_hostname=true) is kept.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps

source_apk="$HYOS_PARTITION_DIR/overlay/NetworkStackOverlay.apk"
[[ -f $source_apk ]] || { echo "Error: NetworkStack overlay missing: $source_apk" >&2; exit 1; }
work="$HYOS_BUILD_DIR/NetworkStackOverlay"
rm -rf -- "$work"
mkdir -p -- "$HYOS_BUILD_DIR"
apktool d -q -f -o "$work" "$source_apk"
grep -q 'android:targetPackage="com.android.networkstack"' "$work/AndroidManifest.xml" || {
    echo 'Error: the overlay no longer targets com.android.networkstack; the donor changed.' >&2; exit 1; }
grep -rqF 'connect.rom.miui.com' "$work/res" || {
    echo 'Error: connect.rom.miui.com not found in the overlay; the donor changed.' >&2; exit 1; }
# Drop every config_captive_portal_* string, array and public id; a values file left without resources goes.
perl -0pi -e '
    s{[ \t]*<string name="config_captive_portal_[a-z_]+"[^>]*>[^<]*</string>\n}{}g;
    s{[ \t]*<string-array name="config_captive_portal_[a-z_]+">.*?</string-array>\n}{}gs;
    s{[ \t]*<array name="config_captive_portal_[a-z_]+">.*?</array>\n}{}gs;
    s{[ \t]*<public type="[a-z]+" name="config_captive_portal_[a-z_]+" id="0x[0-9a-f]+" />\n}{}g;
' "$work"/res/values/*.xml
for f in "$work"/res/values/*.xml; do
    grep -q '<[a-z-]* name=' "$f" || rm -f -- "$f"
done
! grep -rqE 'captive_portal|miui\.com|baidu|qq\.com|aliyun' "$work/res" || {
    echo 'Error: a China validation URL is still in the overlay.' >&2; exit 1; }
grep -q '<bool name="config_dhcp_client_hostname">true</bool>' "$work/res/values/bools.xml" || {
    echo 'Error: config_dhcp_client_hostname lost.' >&2; exit 1; }
mkdir -p "$HYOS_OUTPUT_DIR/product/overlay"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/NetworkStackOverlay.apk" "$work"
