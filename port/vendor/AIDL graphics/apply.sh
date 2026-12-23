#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Integrates At30c's graphics chain without replacing Mali, HWC2 or the camera mapper.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
vendor=${HYOS_PORT_DIR:?}/vendor
# The chain (AIDL allocator V2 and Stable-C mapper) sits on the vendor's gralloc: the LineageOS
# gralloc1 module (gralloc.universal990, gralloc.universal9611) or, since the 28-29/11/2026 Exynos
# 990 device commits, Arm's HIDL gralloc 4.0 (allocator and mapper 4.0-impl, no gralloc1 module).
# From 22/12 to 23/12/2026 the chain stepped aside on gralloc 4 and the HyperOS libui used the HIDL
# allocator and mapper directly, but the Xiaomi MIVI camera core waits for the AIDL allocator and
# loads the Stable-C mapper it names, so the camera did not open (0.4.0). The gralloc 4 variant
# (modules/exynos990/graphics_aidl/src/gralloc4) puts the chain back over the HIDL libraries; with
# the AIDL allocator declared the HyperOS libui uses this mapper (Gralloc5) in every process.
gralloc=0
if compgen -G "$vendor/lib64/hw/gralloc.universal*.so" > /dev/null; then
    gralloc=1
elif [[ -f $vendor/lib64/hw/android.hardware.graphics.mapper@4.0-impl.so &&
        -f $vendor/lib64/hw/android.hardware.graphics.allocator@4.0-impl.so ]]; then
    gralloc=4
else
    echo 'Error: the vendor has neither the LineageOS gralloc1 module (gralloc.universal*.so) nor gralloc 4.' >&2
    exit 1
fi
suffix=-lineage
output=${HYOS_GRAPHICS_OUTPUT_DIR:-"$HYOS_OUT_DIR/graphics/$HYOS_DEVICE$suffix"}
built=1
[[ ! -f $output/current/GRALLOC ]] || built=$(< "$output/current/GRALLOC")
if [[ ! -f $output/current/BUILD-INPUTS.sha256 || $built != "$gralloc" ]] ||
    ! sha256sum --status -c "$output/current/BUILD-INPUTS.sha256"; then
    bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
bash "$root/scripts/graphics_build.sh" "$HYOS_DEVICE" --stage install \
    --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
