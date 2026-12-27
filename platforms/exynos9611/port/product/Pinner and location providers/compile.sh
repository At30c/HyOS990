#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the HyosExynos9611Overlay RRO (target android, static) from overlay/; the values and their reasons are in
# overlay/res/values. Same build as port/product/Touch low power during AOD.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps
work="$HYOS_BUILD_DIR/HyosExynos9611Overlay"
rm -rf -- "$work"
mkdir -p -- "$HYOS_BUILD_DIR" "$HYOS_OUTPUT_DIR/product/overlay"
cp -r -- "$HYOS_MODULE_DIR/overlay" "$work"
apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/HyosExynos9611Overlay.apk" "$work"
