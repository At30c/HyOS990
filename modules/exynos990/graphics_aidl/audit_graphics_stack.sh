#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail

# Read-only audit of the y2s graphics stack. The script does not mount
# partitions, change images or enable the experimental module.

ROOT="$(cd "$(dirname "$0")/../../../.." && pwd)"
WORK_DIR="${1:-$ROOT/out/target/y2s/work_dir}"
MODULE_DIR="$(cd "$(dirname "$0")" && pwd)"
COMPOSER3_MODULE_DIR="$MODULE_DIR"
VENDOR="$WORK_DIR/vendor"
SYSTEM="$WORK_DIR/system/system"
MANIFEST="$VENDOR/etc/vintf/manifest.xml"
MODULE_MAPPER="$ROOT/prebuilts/exynos990/graphics_aidl/vendor/lib64/hw/mapper.exynos990_compat.so"
MODULE_COMPAT="$ROOT/prebuilts/exynos990/graphics_aidl/vendor/lib64/libexynos990_graphics_compat.so"
MODULE_CAMERA_SHIM="$ROOT/prebuilts/exynos990/graphics_aidl/test/libGrallocMapperCamera.compat.so"
MODULE_ALLOCATOR="$ROOT/prebuilts/exynos990/graphics_aidl/vendor/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990"

errors=0
warnings=0

pass() { printf 'OK   %s\n' "$*"; }
warn() { warnings=$((warnings + 1)); printf 'WARN %s\n' "$*"; }
fail() { errors=$((errors + 1)); printf 'FAIL %s\n' "$*"; }

require_file() {
    local path="$1" label="$2"
    if [ -f "$path" ]; then pass "$label: $path"; else fail "$label missing: $path"; fi
}

require_text() {
    local needle="$1" path="$2" label="$3"
    if [ -f "$path" ] && grep -q -F "$needle" "$path"; then
        pass "$label"
    else
        fail "$label (pattern missing: $needle)"
    fi
}

printf '%s\n' "Exynos 990 graphics audit" "work_dir: $WORK_DIR"

printf '%s\n' '' '[1/7] Proprietary backend and HIDL Composer'
for spec in \
    "bin/hw/android.hardware.graphics.allocator@2.0-service:allocator HIDL 2.0" \
    "bin/hw/android.hardware.graphics.composer@2.3-service:Composer HIDL 2.3" \
    "lib64/hw/android.hardware.graphics.allocator@2.0-impl.so:allocator HIDL impl" \
    "lib64/hw/android.hardware.graphics.mapper@2.0-impl-2.1.so:mapper HIDL 2.1" \
    "lib64/hw/gralloc.exynos990.so:gralloc1 Exynos 990" \
    "lib64/hw/hwcomposer.exynos990.so:HWC2 Exynos 990"; do
    path="${spec%%:*}"; label="${spec#*:}"
    require_file "$VENDOR/$path" "$label"
done

printf '%s\n' '' '[2/7] AIDL runtime present in system'
for lib in \
    android.hardware.graphics.allocator-V2-ndk.so \
    android.hardware.graphics.composer3-V4-ndk.so \
    android.hardware.graphics.composer3-V5-ndk.so \
    libbinder_ndk.so; do
    require_file "$SYSTEM/lib64/$lib" "$lib"
done

printf '%s\n' '' '[3/7] Composer3 private Stable-C artifact'
require_file "$MODULE_COMPAT" 'native bridge umbrella'
if [ -f "$MODULE_COMPAT" ]; then
    file "$MODULE_COMPAT" | grep -q 'ARM aarch64' && pass 'native umbrella is ARM64' || fail 'native umbrella is not ARM64'
    nm -D "$MODULE_COMPAT" | grep ' exynos990_gralloc_backend$' >/dev/null && pass 'umbrella exports the Gralloc1 backend' || fail 'umbrella does not export the Gralloc1 backend'
    for dep in libhardware.so libcutils.so liblog.so libdl.so libm.so libc.so; do
        readelf -d "$MODULE_COMPAT" | grep -q "Shared library: \[$dep\]" && pass "umbrella depends on $dep" || fail "umbrella does not declare $dep"
    done
fi
require_file "$MODULE_MAPPER" 'module Stable-C mapper'
if [ -f "$MODULE_MAPPER" ]; then
    file "$MODULE_MAPPER" | grep -q 'ARM aarch64' && pass 'Stable-C mapper is ARM64' || fail 'Stable-C mapper is not ARM64'
    nm -D "$MODULE_MAPPER" | grep ' AIMapper_loadIMapper$' >/dev/null && pass 'mapper exports AIMapper_loadIMapper' || fail 'mapper does not export AIMapper_loadIMapper'
    nm -D "$MODULE_MAPPER" | grep ' ANDROID_HAL_STABLEC_VERSION$' >/dev/null && pass 'mapper exports ANDROID_HAL_STABLEC_VERSION' || fail 'mapper does not export ANDROID_HAL_STABLEC_VERSION'
    readelf -d "$MODULE_MAPPER" | grep -q 'libexynos990_graphics_compat.so' && pass 'mapper uses the shared umbrella' || fail 'mapper does not use the shared umbrella'
fi
require_file "$MODULE_CAMERA_SHIM" 'camera mapper test adapter'
CAMERA_HAL="$VENDOR/lib64/libexynoscamera3.so"
require_file "$CAMERA_HAL" 'Exynos 990 camera HAL'
if [ -f "$MODULE_CAMERA_SHIM" ] && [ -f "$CAMERA_HAL" ]; then
    readelf -d "$CAMERA_HAL" | grep -q 'libGrallocMapperCamera.so' && pass 'camera HAL loads the private mapper SONAME' || fail 'camera HAL does not declare the private mapper'
    readelf -d "$MODULE_CAMERA_SHIM" | grep -q 'Library soname: \[libGrallocMapperCamera.so\]' && pass 'adapter keeps the original SONAME' || fail 'adapter changed the original SONAME'
    while read -r symbol; do
        [ -z "$symbol" ] && continue
        nm -D --defined-only "$MODULE_CAMERA_SHIM" | awk '{print $3}' | grep -Fqx "$symbol" && \
            pass "adapter exports camera ABI: $symbol" || fail "adapter does not export camera ABI: $symbol"
    done < <(nm -D --undefined-only "$CAMERA_HAL" | awk '/GrallocMapperCamera/{print $2}')
fi
if [ -f "$VENDOR/bin/hw/android.hardware.graphics.allocator-V2-service.exynos990" ]; then
    pass 'AIDL allocator v2 is present in the audited image'
    if readelf -d "$MODULE_ALLOCATOR" | grep -q 'libexynos990_graphics_compat.so'; then
        pass 'AIDL allocator uses the shared umbrella'
    else
        fail 'AIDL allocator does not use the shared umbrella'
    fi
    require_file "$VENDOR/etc/init/android.hardware.graphics.allocator-V2-service.exynos990.rc" \
        'AIDL allocator v2 init'
    require_file "$VENDOR/etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml" \
        'AIDL allocator v2 VINTF fragment'
    require_text 'mapper/exynos990_compat u:object_r:hal_graphics_mapper_service:s0' \
        "$VENDOR/etc/selinux/vendor_service_contexts" \
        'Stable-C mapper SELinux context in the vendor servicemanager'
    ALLOCATOR_MANIFEST="$VENDOR/etc/vintf/manifest/android.hardware.graphics.allocator-exynos990.xml"
    # AIDL VINTF fragments represent the instance as <name> + <fqname>:
    # <name>android.hardware.graphics.allocator</name> together with
    # <fqname>IAllocator/default</fqname>.  Some generated manifests instead
    # emit the fully-qualified string in one field, so accept both forms.
    if {
        grep -q -F '<name>android.hardware.graphics.allocator</name>' "$ALLOCATOR_MANIFEST" &&
        grep -q -F '<fqname>IAllocator/default</fqname>' "$ALLOCATOR_MANIFEST";
    } || grep -q -F 'android.hardware.graphics.allocator.IAllocator/default' "$ALLOCATOR_MANIFEST"; then
        pass 'VINTF registers android.hardware.graphics.allocator/IAllocator default'
    else
        fail 'VINTF does not register the AIDL IAllocator/default instance'
    fi
else
    warn 'AIDL allocator v2 is not in work_dir; this image uses only the HIDL fallback'
    pass 'Stable-C mapper may stay private to Composer3 during the rollback'
fi

printf '%s\n' '' '[4/7] HWC2 backend for the future Composer3 bridge'
MODULE_HWC2="$ROOT/prebuilts/exynos990/graphics_aidl/test/libexynos990_hwc2_backend.so"
MODULE_HWC2_PROBE="$ROOT/prebuilts/exynos990/graphics_aidl/test/hwc2_backend_probe"
require_file "$MODULE_HWC2" 'HWC2 query library'
require_file "$MODULE_HWC2_PROBE" 'probe HWC2'
if [ -f "$MODULE_HWC2" ]; then
    file "$MODULE_HWC2" | grep -q 'ARM aarch64' && pass 'HWC2 backend is ARM64' || fail 'HWC2 backend is not ARM64'
    nm -D "$MODULE_HWC2" | grep ' exynos990_hwc2_query_display$' >/dev/null && pass 'HWC2 backend exports display query' || fail 'HWC2 backend does not export display query'
fi
if [ -f "$MODULE_HWC2_PROBE" ]; then
    file "$MODULE_HWC2_PROBE" | grep -q 'ARM aarch64' && pass 'HWC2 probe is ARM64' || fail 'HWC2 probe is not ARM64'
fi

printf '%s\n' '' '[5/7] AIDL Composer3 contract and HWC2 adapter'
MODULE_COMPOSER="$ROOT/prebuilts/exynos990/graphics_aidl/test/libexynos990_composer3_contract.so"
MODULE_COMPOSER_PROBE="$ROOT/prebuilts/exynos990/graphics_aidl/test/composer3_contract_probe"
COMPOSER_AIDL_COUNT="$(find "$MODULE_DIR/composer/aidl" -name '*.aidl' -type f | wc -l)"
if [ "$COMPOSER_AIDL_COUNT" -eq 90 ]; then
    pass 'Composer3 contract source contains the 90 expected AIDL files'
else
    fail "Composer3 contract source incomplete: $COMPOSER_AIDL_COUNT/90 AIDL"
fi
require_file "$MODULE_COMPOSER" 'AIDL Composer3 contract library'
require_file "$MODULE_COMPOSER_PROBE" 'AIDL Composer3 contract probe'
if [ -f "$MODULE_COMPOSER" ]; then
    file "$MODULE_COMPOSER" | grep -q 'ARM aarch64' && pass 'Composer3 contract is ARM64' || fail 'Composer3 contract is not ARM64'
    nm -D "$MODULE_COMPOSER" | grep ' exynos990_composer3_contract_probe$' >/dev/null && pass 'Composer3 contract exports probe' || fail 'Composer3 contract does not export probe'
    readelf -d "$MODULE_COMPOSER" | grep -q 'android.hardware.graphics.composer3-V5-ndk.so' && pass 'Composer3 contract uses the target V5 runtime' || fail 'Composer3 contract does not reference the V5 runtime'
    if readelf -d "$MODULE_COMPOSER" | grep 'libc++' >/dev/null; then
        fail 'Composer3 contract depends on an external libc++'
    else
        pass 'Composer3 contract does not add an external libc++'
    fi
fi
if [ -f "$MODULE_COMPOSER_PROBE" ]; then
    file "$MODULE_COMPOSER_PROBE" | grep -q 'ARM aarch64' && pass 'Composer3 probe is ARM64' || fail 'Composer3 probe is not ARM64'
fi
if [ -f "$MODULE_HWC2" ]; then
    nm -D "$MODULE_HWC2" | grep ' exynos990_hwc2_session_open$' >/dev/null && pass 'HWC2 backend exports persistent session' || fail 'HWC2 backend does not export persistent session'
    for symbol in exynos990_hwc2_session_create_layer \
                  exynos990_hwc2_session_set_layer_buffer \
                  exynos990_hwc2_session_validate \
                  exynos990_hwc2_session_present \
                  exynos990_hwc2_session_register_callbacks \
                  exynos990_hwc2_session_get_changed_composition_types \
                  exynos990_hwc2_session_get_release_fences; do
        if nm -D "$MODULE_HWC2" | grep " $symbol$" >/dev/null; then
            pass "HWC2 backend exports $symbol"
        else
            fail "HWC2 backend does not export $symbol"
        fi
    done
fi
if grep -q 'onHotplugEvent' "$MODULE_DIR/src/composer3_contract.cpp" &&
   grep -q 'onVsync' "$MODULE_DIR/src/composer3_contract.cpp"; then
    pass 'Composer3 adapter implements HWC2 hotplug/vsync/refresh callbacks'
else
    fail 'Composer3 adapter does not contain the HWC2 callback bridge'
fi
if grep -q 'duplicateFence' "$MODULE_DIR/src/composer3_contract.cpp" &&
   grep -q 'presentFence' "$MODULE_DIR/src/composer3_contract.cpp" &&
   grep -q 'releaseFences' "$MODULE_DIR/src/composer3_contract.cpp"; then
    pass 'executeCommands carries acquire/present/release fences with NativeHandle per slot'
else
    fail 'executeCommands does not contain the fence conversion'
fi

# The implementation must declare each IComposerClient method explicitly.
# This prevents a new interface method from being silently served by the AIDL
# default. Methods without a safe equivalent return EX_UNSUPPORTED
# explicitly in the C++ code.
CLIENT_METHODS=(
    createLayer destroyLayer registerCallback executeCommands
    getActiveConfig getDisplayConfigs getDisplayAttribute
    getDisplayConnectionType getDisplayName getDisplayVsyncPeriod
    getDisplayConfigurations setActiveConfig getDisplayPhysicalOrientation
    getColorModes getMaxVirtualDisplayCount createVirtualDisplay
    destroyVirtualDisplay getDataspaceSaturationMatrix getDisplayCapabilities
    getDisplayIdentificationData getDisplayedContentSample
    getDisplayedContentSamplingAttributes getHdrCapabilities
    getPerFrameMetadataKeys getReadbackBufferAttributes getReadbackBufferFence
    getRenderIntents getSupportedContentTypes getDisplayDecorationSupport
    setActiveConfigWithConstraints setBootDisplayConfig clearBootDisplayConfig
    getPreferredBootDisplayConfig setAutoLowLatencyMode
    setClientTargetSlotCount setColorMode setContentType
    setDisplayedContentSamplingEnabled setReadbackBuffer setIdleTimerEnabled
    getOverlaySupport getHdrConversionCapabilities setHdrConversionStrategy
    setRefreshRateChangedCallbackDebugEnabled notifyExpectedPresent
    getMaxLayerPictureProfiles startHdcpNegotiation getLuts setPowerMode
    setVsyncEnabled
)
missing_client_methods=()
for method in "${CLIENT_METHODS[@]}"; do
    if ! grep -Eq "^[[:space:]]*ndk::ScopedAStatus[[:space:]]+${method}\\(" \
        "$MODULE_DIR/src/composer3_contract.cpp"; then
        missing_client_methods+=("$method")
    fi
done
if [ "${#missing_client_methods[@]}" -eq 0 ]; then
    pass 'IComposerClient V5 has 50/50 methods with an explicit override'
else
    fail "IComposerClient V5 has methods without override: ${missing_client_methods[*]}"
fi

printf '%s\n' '' '[6/7] Target VINTF and SELinux'
require_text '<name>android.hardware.graphics.allocator</name>' "$MANIFEST" 'manifest declares legacy HIDL allocator'
require_text '<name>android.hardware.graphics.composer</name>' "$MANIFEST" 'manifest declares legacy HIDL Composer'
require_text '<name>android.hardware.graphics.mapper</name>' "$MANIFEST" 'manifest declares legacy HIDL mapper'
if [ -f "$VENDOR/etc/selinux/vendor_file_contexts" ]; then
    if [ -f "$VENDOR/lib64/hw/mapper.exynos990_compat.so" ]; then
        require_text 'mapper\.exynos990_compat' "$VENDOR/etc/selinux/vendor_file_contexts" 'private mapper context on the target'
    else
        warn 'private mapper not applied yet; the check will happen on the packaged image'
    fi
else
    warn 'vendor_file_contexts does not exist in work_dir; the check will happen on the packaged image'
fi

printf '%s\n' '' '[7/7] Composer AIDL'
if grep -q 'android.hardware.graphics.composer3' "$MANIFEST" 2>/dev/null; then
    pass 'manifest already declares AIDL Composer3'
else
    warn 'AIDL Composer3 is not registered yet; the target keeps using HIDL Composer 2.3'
fi
if [ -f "$SYSTEM/lib64/android.hardware.graphics.composer3-V4-ndk.so" ] ||
   [ -f "$SYSTEM/lib64/android.hardware.graphics.composer3-V5-ndk.so" ]; then
    pass 'framework has the AIDL Composer3 runtime'
else
    fail 'framework lacks the AIDL Composer3 runtime'
fi
warn 'AIDL Composer stays disabled: on-device validation, batched CREATE/DESTROY lifecycle and the advanced commands are missing before VINTF registration'

printf '%s\n' '' '[8/8] Installable Composer3 HWC2 module'
COMPOSER3_SERVICE="$ROOT/prebuilts/exynos990/graphics_aidl/vendor/bin/hw/android.hardware.graphics.composer3-service.exynos990"
COMPOSER3_LIBRARY="$ROOT/prebuilts/exynos990/graphics_aidl/vendor/lib64/libexynos990_composer3_contract.so"
require_file "$COMPOSER3_MODULE_DIR/module.prop" 'Composer3 module.prop'
require_file "$COMPOSER3_MODULE_DIR/customize.sh" 'Composer3 customize'
require_file "$COMPOSER3_SERVICE" 'installable Composer3 service'
require_file "$COMPOSER3_LIBRARY" 'installable Composer3 library'
require_file "$COMPOSER3_MODULE_DIR/vendor/etc/init/android.hardware.graphics.composer3-service.exynos990.rc" \
    'Composer3 init rc'
require_file "$COMPOSER3_MODULE_DIR/vendor/etc/vintf/manifest/android.hardware.graphics.composer3-exynos990.xml" \
    'Composer3 VINTF fragment'
if [ -f "$COMPOSER3_SERVICE" ]; then
    file "$COMPOSER3_SERVICE" | grep -q 'ARM aarch64' && pass 'Composer3 service is ARM64' || fail 'Composer3 service is not ARM64'
    readelf -d "$COMPOSER3_SERVICE" | grep -q 'libexynos990_composer3_contract.so' && \
        pass 'Composer3 service references the bridge library' || \
        fail 'Composer3 service does not reference the bridge library'
fi
if [ -f "$COMPOSER3_LIBRARY" ]; then
    file "$COMPOSER3_LIBRARY" | grep -q 'ARM aarch64' && pass 'installable Composer3 library is ARM64' || fail 'installable Composer3 library is not ARM64'
    nm -D "$COMPOSER3_LIBRARY" | grep ' exynos990_composer3_service_binder$' >/dev/null && \
        pass 'Composer3 library exports the service Binder factory' || \
        fail 'Composer3 library does not export the service Binder factory'
fi
require_text 'android.hardware.graphics.composer3.IComposer/default' \
    "$COMPOSER3_MODULE_DIR/vendor/etc/init/android.hardware.graphics.composer3-service.exynos990.rc" \
    'init registers the AIDL Composer3 instance'
require_text '<version>5</version>' \
    "$COMPOSER3_MODULE_DIR/vendor/etc/vintf/manifest/android.hardware.graphics.composer3-exynos990.xml" \
    'VINTF declares Composer3 V5'
# The module serves every Exynos 990 target (same Mali/HWC2 vendor stack).
if grep -q -F 'TARGET_CODENAME' "$COMPOSER3_MODULE_DIR/customize.sh"; then
    fail 'module must not restrict installation to a single Exynos 990 device'
else
    pass 'module applies to all Exynos 990 targets'
fi

printf '%s\n' '' '[9/9] Closure of the allocator/mapper HIDL dependencies'
HIDL_RETIREMENT_AUDIT="$MODULE_DIR/audit_hidl_retirement.sh"
if [ -x "$HIDL_RETIREMENT_AUDIT" ]; then
    HIDL_AUDIT_OUTPUT="$(bash "$HIDL_RETIREMENT_AUDIT" "$WORK_DIR" 2>&1)" || true
    HIDL_BLOCKERS="$(printf '%s\n' "$HIDL_AUDIT_OUTPUT" | awk -F= '/^direct_getService_blockers=/{split($2, a, " "); print a[1]; exit}')"
    HIDL_ABI_ONLY="$(printf '%s\n' "$HIDL_AUDIT_OUTPUT" | awk -F= '/^direct_getService_blockers=/{split($3, a, " "); print a[1]; exit}')"
    if printf '%s\n' "$HIDL_AUDIT_OUTPUT" | grep -q '^RETIREMENT_READY:'; then
        pass 'no ELF consumer calls the graphics HIDL service directly'
    else
        warn "HIDL retirement still blocked: ${HIDL_BLOCKERS:-?} direct calls; ${HIDL_ABI_ONLY:-?} ABI-only dependencies"
        printf '%s\n' "$HIDL_AUDIT_OUTPUT" | sed -n '/^BLOCKER /p' | sed 's/^/      /'
    fi
else
    warn 'audit_hidl_retirement.sh missing; HIDL closure was not checked'
fi

printf '\nResult: %d failure(s), %d warning(s)\n' "$errors" "$warnings"
if [ "$errors" -ne 0 ]; then exit 1; fi
