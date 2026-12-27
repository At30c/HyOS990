#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the HyosIslandOverlay RRO (target miui.systemui.plugin, static) from
# overlay/. MIUISystemUIPlugin sizes the compact island only by the
# island_height and small_island_width resources (34 dp in the donor); the real cutout
# height mode only enlarges the island. Galaxy F41/M21s values in overlay/res/values/dimens.xml
# (devices/y2s has the S20+ ones); drawable-mdpi/charger_glow_icon.png is the 28x28 copy that keeps the charging island
# percentage centered in a 28 dp island (AGENTS 26/11/2026).
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps

target="$HYOS_PARTITION_DIR/app/MIUISystemUIPlugin/MIUISystemUIPlugin.apk"
[[ -f $target ]] || { echo "Error: MIUISystemUIPlugin missing: $target" >&2; exit 1; }
work="$HYOS_BUILD_DIR/HyosIslandOverlay"
rm -rf -- "$work"
mkdir -p -- "$HYOS_BUILD_DIR"
cp -r -- "$HYOS_MODULE_DIR/overlay" "$work"
mkdir -p "$HYOS_OUTPUT_DIR/product/overlay"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/HyosIslandOverlay.apk" "$work"
