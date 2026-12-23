#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the HyosTouchAodOverlay RRO (target android, static) from overlay/.
# The LineageOS libperfmgr power HAL (S20+ and M21s vendors) opens the touchscreen with its INTERACTIVE
# hint (/sys/class/sec/tsp/input/enabled = 1) and closes it otherwise; a closed sec_ts/Melfas touchscreen
# with aot_enable,1 sits in low power and turns a double tap into KEY_WAKEUP. With the default
# config_powerDecoupleInteractiveModeFromDisplay=false, PowerManagerService sends INTERACTIVE whenever the
# display is not OFF, and the HyperOS always-on display runs it in DOZE: the touchscreen went back to
# normal mode under the AOD and a double tap was two plain taps (M21s, 21/12/2026). Decoupled, the
# INTERACTIVE hint follows the wakefulness (Dozing = not interactive).
# Priority 999: on the S20+ the nezha FrameworksResCommon_Sys overlay (android.overlay.common, also
# /product/overlay, priority 100) sets the same bool to false and won over our former priority 10, so
# the resolved value stayed false and double tap still failed over the AOD (22/12/2026, 0.4.0); the
# M21s donor's overlay does not set it. Static overlays of one partition are ordered by priority.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps
work="$HYOS_BUILD_DIR/HyosTouchAodOverlay"
rm -rf -- "$work"
mkdir -p -- "$HYOS_BUILD_DIR" "$HYOS_OUTPUT_DIR/product/overlay"
cp -r -- "$HYOS_MODULE_DIR/overlay" "$work"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/HyosTouchAodOverlay.apk" "$work"
