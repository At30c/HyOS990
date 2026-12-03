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
# Widths and native mode from devices/<device>/device.conf (PANEL_RESOLUTION_SWITCH, native first;
# PANEL_WIDTH x PANEL_HEIGHT).
read -r -a widths <<< "${HYOS_DEV_PANEL_RESOLUTION_SWITCH:-}"
(( ${#widths[@]} >= 2 )) || fail "PANEL_RESOLUTION_SWITCH in device.conf needs at least two widths (native first); without a switch, disable this module in devices/<device>/port."
[[ ${widths[0]} == "${HYOS_DEV_PANEL_WIDTH:-}" ]] || fail "PANEL_RESOLUTION_SWITCH must start with PANEL_WIDTH (${HYOS_DEV_PANEL_WIDTH:-unset})."
for w in "${widths[@]}"; do [[ $w =~ ^[1-9][0-9]{2,4}$ ]] || fail "invalid width in PANEL_RESOLUTION_SWITCH: $w"; done
block="    <!-- HyOS990: WQHD+/FHD+ resolution switch (Samsung ${HYOS_DEV_PANEL_WIDTH}x${HYOS_DEV_PANEL_HEIGHT:?} panel) -->
    <integer-array name=\"screen_resolution_supported\">"
for w in "${widths[@]}"; do block+=$'\n'"        <item>$w</item>"; done
block+=$'\n    </integer-array>'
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
grep -Fq "<item>${widths[0]}</item>" "$temporary" || fail 'block not inserted.'
cat -- "$temporary" > "$xml"
