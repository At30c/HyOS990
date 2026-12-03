#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests the real integration in an isolated tree, preserving the HIDL camera/allocator.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=${1:-y2slte}
result="$HYOS_OUT_DIR/graphics/$device-lineage/current"
original="$HYOS_OUT_DIR/port/$device-lineage/fs"
[[ -d $result && -d $original/vendor ]] || { echo 'Error: prepare the port and build the graphics before this test.' >&2; exit 1; }
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/graphics-install.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/port/fs/vendor/lib64" "$work/port/fs/system/system/etc" "$work/graphics"
cp -a -- "$original/vendor/etc" "$work/port/fs/vendor/"
cp -- "$original/vendor/lib64/libGrallocMapperCamera.so" "$work/port/fs/vendor/lib64/"
cp -a -- "$original/system/system/etc/selinux" "$work/port/fs/system/system/etc/"
cp -aL -- "$result" "$work/graphics/result"
ln -s result "$work/graphics/current"
run() {
    HYOS_MODULE_DIR="$root/platforms/exynos990/port/vendor/AIDL graphics" bash "$root/scripts/graphics_build.sh" "$device" \
        --stage install --port-dir "$work/port" --output "$work/graphics"
}
run
vendor="$work/port/fs/vendor"
for relative in "${HYOS_GRAPHICS_ARTIFACTS[@]}"; do cmp "$result/vendor/$relative" "$vendor/$relative"; done
cmp "$original/vendor/lib64/libGrallocMapperCamera.so" "$vendor/lib64/libGrallocMapperCamera.so"
cmp "$original/vendor/etc/init/android.hardware.graphics.allocator@2.0-service.rc" "$vendor/etc/init/android.hardware.graphics.allocator@2.0-service.rc"
grep -q '^[[:space:]]*disabled$' "$vendor/etc/init/android.hardware.graphics.composer@2.3-service.rc"
grep -q '^[[:space:]]*disabled$' "$vendor/etc/init/graphics_allocator_trace.rc"
grep -Fqx 'mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0' "$vendor/etc/selinux/vendor_service_contexts"
grep -Fqx '/vendor/lib64/hw/mapper\.exynos990_compat\.so u:object_r:same_process_hal_file:s0' "$vendor/etc/selinux/vendor_file_contexts"
cmp "$original/vendor/etc/selinux/vendor_sepolicy.cil" "$vendor/etc/selinux/vendor_sepolicy.cil"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin"
"$tc/llvm-readelf" --dyn-syms --wide "$vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990" > "$work/allocator-symbols"
grep -q 'AIBinder_markVintfStability' "$work/allocator-symbols"
"$tc/llvm-nm" -D "$vendor/lib64/hw/mapper.exynos990_compat.so" > "$work/mapper-symbols"
grep -q ' AIMapper_loadIMapper$' "$work/mapper-symbols"
grep -q ' ANDROID_HAL_STABLEC_VERSION$' "$work/mapper-symbols"
cp -- "$vendor/etc/selinux/vendor_service_contexts" "$work/contexts-first"
run
cmp "$vendor/etc/selinux/vendor_service_contexts" "$work/contexts-first"
printf 'corrupted\n' >> "$work/graphics/result/vendor/lib64/hw/mapper.exynos990_compat.so"
if run > "$work/error.log" 2>&1; then echo 'Error: a corrupted result was accepted.' >&2; exit 1; fi
cmp "$result/vendor/lib64/hw/mapper.exynos990_compat.so" "$vendor/lib64/hw/mapper.exynos990_compat.so"
echo 'Graphics: real ARM64 install, HIDL camera, VINTF stability, contexts, reapplication and corruption passed.'
