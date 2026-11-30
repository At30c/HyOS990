#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$ROOT/../../../.." && pwd)"
WORK_DIR="${1:-$REPO/out/target/y2s/work_dir}"
CAMERA_HAL="$WORK_DIR/vendor/lib64/libexynoscamera3.so"
STOCK_GRALLOC="$WORK_DIR/vendor/lib64/hw/gralloc.exynos990.so"
S26_MAPPER="$REPO/out/fw/SM-S947B_EUX/vendor/lib64/hw/mapper.stableC-impl-sgr.so"

pass() { printf 'PASS: %s\n' "$1"; }
fail() { printf 'FAIL: %s\n' "$1" >&2; exit 1; }

[ -f "$ROOT/docs/CAMERA_DRIVER_SPLIT.md" ] || fail 'camera layers not documented'
[ -f "$ROOT/src/camera_mapper_compat.cpp" ] || fail 'HIDL facade missing'
[ -f "$ROOT/src/mapper.cpp" ] || fail 'AIDL mapper missing'
[ -f "$ROOT/src/allocator_service.cpp" ] || fail 'AIDL allocator missing'
[ -f "$ROOT/include/exynos990/graphics_contract.h" ] || fail 'Exynos contract missing'
pass 'code layers present'

grep -q 'kAidlCameraOutput' "$ROOT/include/exynos990/graphics_contract.h" ||
    fail 'CAMERA_OUTPUT is not mapped'
grep -q 'kAidlCameraInput' "$ROOT/include/exynos990/graphics_contract.h" ||
    fail 'CAMERA_INPUT is not mapped'
grep -q 'kExynosCameraYuv = 0x11d' "$ROOT/include/exynos990/graphics_contract.h" ||
    fail 'private format 0x11d is not protected'
grep -q 'kExynosCameraMotionYuv = 0x11e' "$ROOT/include/exynos990/graphics_contract.h" ||
    fail 'private Motion Photo format 0x11e is not protected'
grep -q 'isExynosPrivateCameraYuv(format)' "$ROOT/src/mapper.cpp" ||
    fail 'mapper does not send 0x11d/0x11e through the proprietary LOCK_FLEX'
grep -q 'exynos990_aidl_camera_lock_ycbcr' "$ROOT/src/camera_mapper_compat.cpp" ||
    fail 'HIDL facade does not forward lock to the AIDL core'
grep -q 'exynos990_aidl_camera_unlock' "$ROOT/src/camera_mapper_compat.cpp" ||
    fail 'HIDL facade does not forward unlock to the AIDL core'
grep -q 'cameraLockFlexAsync' "$ROOT/src/mapper.cpp" ||
    fail 'AIDL core does not preserve the proprietary LOCK_FLEX'
grep -q 'cameraUnlock' "$ROOT/src/mapper.cpp" ||
    fail 'AIDL core does not preserve the proprietary unlock'
pass 'S20+ physical contract preserved'

if grep -R -n -E 'mapper\.stableC-impl-sgr|android\.hardware\.graphics\.allocator-aidl-service-sgr|camera\.s5e|libsamsungcamerahwl' \
        "$ROOT/src" "$ROOT/include" >/dev/null 2>&1; then
    fail 'S26+ runtime reference found in the y2s code'
fi
pass 'no S26+ SGR blob or handle enters the code'

if [ -f "$CAMERA_HAL" ]; then
    grep -q 'libGrallocMapperCamera.so' <(readelf -d "$CAMERA_HAL") ||
        fail 'camera HAL does not declare the expected legacy mapper'
    pass 'camera HAL still uses the expected ABI facade'
else
    printf 'WARN: HAL not found at %s; ELF audit skipped\n' "$CAMERA_HAL"
fi

if [ -f "$STOCK_GRALLOC" ]; then
    # Do not use grep -q here: with pipefail, grep would exit before nm and
    # turn nm's normal SIGPIPE into a false negative.
    nm -D "$STOCK_GRALLOC" 2>/dev/null | grep '_Z28mali_gralloc_lock_flex_async' >/dev/null ||
        fail 'original gralloc does not export LOCK_FLEX'
    pass 'original gralloc exports LOCK_FLEX'
else
    printf 'WARN: original gralloc not found at %s\n' "$STOCK_GRALLOC"
fi

if [ -f "$S26_MAPPER" ]; then
    printf 'INFO: S26+ used only as a semantic reference: %s\n' "$S26_MAPPER"
else
    printf 'WARN: S26+ mapper not found; semantic comparison limited\n'
fi

pass 'camera split audit completed'
