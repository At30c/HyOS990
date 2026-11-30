#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Integrates At30c's graphics chain without replacing Mali, HWC2 or the camera mapper.
set -Eeuo pipefail
root=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$root/scripts/dependencies.sh"
suffix=-lineage
output=${HYOS_GRAPHICS_OUTPUT_DIR:-"$HYOS_OUT_DIR/graphics/$HYOS_DEVICE$suffix"}
if [[ ! -f $output/current/BUILD-INPUTS.sha256 ]] ||
    ! sha256sum --status -c "$output/current/BUILD-INPUTS.sha256"; then
    bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --stage install \
    --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
