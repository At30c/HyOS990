#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Declares in the nezha device_features the widths supported by the HyperOS
# resolution switch. Settings, SystemUI and miui-services read
# screen_resolution_supported via FeatureParser.getIntArray: the first item is
# the QHD width and the second the FHD one; with fewer than two items the feature disappears.
# Since the Samsung panel has physical modes 1440x3200 and 1080x2400,
# WindowManagerServiceImpl enables mSupportActiveModeSwitch and also switches the
# physical mode (DisplayModeDirectorStub.updateDisplaySize). Same format used
# by Xiaomi on WQHD+ devices (e.g. Xiaomi 12 Pro/13 Pro/14 Pro).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

xml="$HYOS_PARTITION_DIR/etc/device_features/nezha.xml"
[[ -f $xml ]] || fail "device_features missing: $xml"
block='    <!-- HyOS990: WQHD+/FHD+ resolution switch (Samsung 1440x3200 panel) -->
    <integer-array name="screen_resolution_supported">
        <item>1440</item>
        <item>1080</item>
    </integer-array>'
if grep -q 'name="screen_resolution_supported"' "$xml"; then
    # Reapplication: only accepts the block identical to this module's.
    grep -Fq '<!-- HyOS990: WQHD+/FHD+ resolution switch' "$xml" || \
        fail 'screen_resolution_supported already exists with unknown origin; it will not be changed.'
    exit 0
fi
[[ $(grep -c '^</features>' "$xml") -eq 1 ]] || fail 'single closing </features> not found.'
temporary="$HYOS_BUILD_DIR/nezha.xml"
mkdir -p -- "$HYOS_BUILD_DIR"
BLOCK=$block awk '/^<\/features>/ { print ENVIRON["BLOCK"] } { print }' "$xml" > "$temporary"
[[ $(grep -c '<item>1440</item>' "$temporary") -ge 1 ]] || fail 'block not inserted.'
cat -- "$temporary" > "$xml"
