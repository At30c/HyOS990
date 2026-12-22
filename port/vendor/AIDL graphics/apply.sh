#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Integrates At30c's graphics chain without replacing Mali, HWC2 or the camera mapper.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
vendor=${HYOS_PORT_DIR:?}/vendor
# The chain (AIDL allocator V2 and Stable-C mapper) sits on the LineageOS gralloc1 module
# (gralloc.universal990, gralloc.universal9611). LineageOS moved the Exynos 990 to gralloc4 with the
# 28-29/11/2026 device commits (HIDL allocator 4.0 service and mapper 4.0, no gralloc1 module): the
# HyperOS libui (Gralloc4Mapper/Gralloc4Allocator) uses those directly once vendor/Legacy gralloc on
# LineageOS has lifted its API level check, so the chain is not built or installed there (22/12/2026).
if ! compgen -G "$vendor/lib64/hw/gralloc.universal*.so" > /dev/null; then
    if [[ -f $vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl.so &&
          -f $vendor/bin/hw/android.hardware.graphics.allocator@4.0-service ]]; then
        echo 'gralloc4 vendor: the HyperOS libui uses its HIDL allocator 4.0 and mapper 4.0; AIDL allocator V2 and Stable-C mapper not installed.'
        exit 0
    fi
    echo 'Error: the vendor has neither the LineageOS gralloc1 module (gralloc.universal*.so) nor gralloc4.' >&2
    exit 1
fi
suffix=-lineage
output=${HYOS_GRAPHICS_OUTPUT_DIR:-"$HYOS_OUT_DIR/graphics/$HYOS_DEVICE$suffix"}
if [[ ! -f $output/current/BUILD-INPUTS.sha256 ]] ||
    ! sha256sum --status -c "$output/current/BUILD-INPUTS.sha256"; then
    bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --stage install \
    --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
