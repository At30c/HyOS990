#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail
root=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$root/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps

# Samsung vendor overlay framework-res__auto_generated_rro_vendor.apk, decoded once and kept in
# configs/samsung-stock/values (the Samsung firmware is no longer extracted, 29/11/2026).
export HYOS_STOCK_VALUES="$root/configs/samsung-stock/values"
[[ -f $HYOS_STOCK_VALUES/arrays.xml && -f $HYOS_STOCK_VALUES/dimens.xml ]] || { echo "Error: Samsung stock values missing: $HYOS_STOCK_VALUES" >&2; exit 1; }
mkdir -p "$HYOS_OUTPUT_DIR/product/overlay"

for apk in AospFrameworkResOverlay DevicesAndroidOverlay DevicesOverlay; do
    work="$HYOS_BUILD_DIR/$apk"
    apktool d -q -s -o "$work" "$HYOS_PARTITION_DIR/overlay/$apk.apk"
    perl "$HYOS_MODULE_DIR/resources.pl" "$apk" "$work/res/values"
    apktool b -q -o "$HYOS_OUTPUT_DIR/product/overlay/$apk.apk" "$work"
done
