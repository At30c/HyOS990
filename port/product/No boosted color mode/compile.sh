#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 (At30c): builds the HyosColorModesOverlay RRO (target android, static, priority 999) with the color modes
# of the donor's common framework overlay (FrameworksResCommon_Sys, android.overlay.common) minus
# COLOR_MODE_BOOSTED (1).
# In BOOSTED, ColorDisplayService has DisplayTransformManager write persist.sys.sf.color_saturation=1.1, and
# SurfaceFlinger applies that saturation matrix to the whole screen. The Exynos HWCs cannot apply a color transform
# (colorTransformHint 1), so every layer, a full-screen game included, was composed on the GPU:
# - M21s (amethyst donor, display_color_mode 1, 01/01/2027): Clash Royale averaged 40.7 FPS and sat at 30 FPS a
#   third of the time; with the matrix off, 56.5 FPS and never 30 (devices/f41/AGENTS.md);
# - S20+ (27/11/2026): 98 % of the frames composed on the GPU; fixed there by the device module Stock display
#   calibration, whose AospFrameworkResOverlay (priority 1000) carries the same list and wins over this one.
# With 1 unavailable, ColorDisplayService falls back to the first available mode (NATURAL, saturation 1.0), also on
# a phone whose display_color_mode is already 1. HyperOS applies its own color schemes through the DisplayFeature HAL.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps

common="$HYOS_PARTITION_DIR/overlay/FrameworksResCommon_Sys.apk"
[[ -f $common ]] || { echo "Error: common framework overlay missing: $common" >&2; exit 1; }
decoded="$HYOS_BUILD_DIR/FrameworksResCommon_Sys"
work="$HYOS_BUILD_DIR/HyosColorModesOverlay"
rm -rf -- "$decoded" "$work"
mkdir -p -- "$HYOS_BUILD_DIR" "$HYOS_OUTPUT_DIR/product/overlay"
apktool d -q -s -f -o "$decoded" "$common"
grep -q 'android:targetPackage="android"' "$decoded/AndroidManifest.xml" || {
    echo 'Error: the common overlay no longer targets android; the donor changed.' >&2; exit 1; }
modes=$(perl -0ne 'if (m{<integer-array name="config_availableColorModes">(.*?)</integer-array>}s) {
        print join(" ", grep { $_ != 1 } $1 =~ m{<item>(-?\d+)</item>}g) }' "$decoded"/res/values/*.xml)
[[ -n $modes ]] || { echo 'Error: config_availableColorModes missing or empty in the common overlay.' >&2; exit 1; }
# NATURAL first: ColorDisplayService takes the first available mode when the saved one is not available.
modes="0 $(tr ' ' '\n' <<< "$modes" | grep -vx 0 | tr '\n' ' ')"
echo "- Color modes: ${modes}(BOOSTED dropped)"
cp -r -- "$HYOS_MODULE_DIR/overlay" "$work"
mkdir -p -- "$work/res/values"
{
    printf '<?xml version="1.0" encoding="utf-8"?>\n<resources>\n'
    printf '    <!-- HyOS990: the common overlay color modes without BOOSTED (1), whose saturation matrix forced GPU composition. -->\n'
    printf '    <integer-array name="config_availableColorModes">\n'
    for m in $modes; do printf '        <item>%s</item>\n' "$m"; done
    printf '    </integer-array>\n</resources>\n'
} > "$work/res/values/arrays.xml"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/HyosColorModesOverlay.apk" "$work"
