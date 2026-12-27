#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Same overlays as devices/y2s/port/product/Stock display calibration, with the Galaxy F41 values of the
# LineageOS f41 overlay (configs/lineage-f41/values) and the panel curve of devices/f41/port/product/Panel brightness.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps
export HYOS_F41_VALUES="$root/configs/lineage-f41/values" HYOS_F41_CURVE="$root/devices/f41/port/product/Panel brightness/curve.txt"
[[ -f $HYOS_F41_VALUES/arrays.xml && -f $HYOS_F41_CURVE ]] || { echo "Error: F41 values missing." >&2; exit 1; }
mkdir -p "$HYOS_OUTPUT_DIR/product/overlay"
for apk in AospFrameworkResOverlay DevicesAndroidOverlay DevicesOverlay MiuiFrameworkResOverlay; do
    work="$HYOS_BUILD_DIR/$apk"
    apktool d -q -s -o "$work" "$HYOS_PARTITION_DIR/overlay/$apk.apk"
    perl "$HYOS_MODULE_DIR/resources.pl" "$apk" "$work/res/values"
    if [[ $apk == DevicesOverlay ]]; then
        # Corner masks with the waterdrop (the mist ones draw its round hole and 144 px corners; rodin has none).
        perl "$HYOS_MODULE_DIR/masks.pl" "$HYOS_BUILD_DIR" 1080 96 56 60 48 "$(perl "$HYOS_MODULE_DIR/resources.pl" cutout-px)"
        # Replaced where the donor overlay has its masks (mist: drawable and drawable-nodpi); a donor without them
        # (rodin, 27/12/2026) gets them in drawable-nodpi, where they override the SystemUI masks by name.
        dirs=()
        for dir in "$work"/res/drawable "$work"/res/drawable-nodpi; do
            [[ -f $dir/screen_round_corner_top.png ]] && dirs+=("$dir")
        done
        added=false
        (( ${#dirs[@]} )) || { mkdir -p "$work/res/drawable-nodpi"; dirs=("$work/res/drawable-nodpi"); added=true; }
        for dir in "${dirs[@]}"; do
            for png in "$HYOS_BUILD_DIR"/screen_round_corner_*.png; do
                [[ $added == true || -f $dir/${png##*/} ]] || { echo "Error: ${png##*/} missing in $dir." >&2; exit 1; }
                cp -- "$png" "$dir/"
            done
        done
    fi
    apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/$apk.apk" "$work"
done
