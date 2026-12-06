#!/usr/bin/env bash
# HyOS990: builds the Exynos MIVI adapter (modules/exynos990/micam_adapter): libmicamera_adapter.so,
# the platform library of the Xiaomi MIVI camera framework taken from the MediaTek rodin HyperOS,
# the provider service hyos_micam_service and hyos_misys_service (a minimal Xiaomi
# IMiSysImpl confined to /data/vendor/camera, for the watermark layouts of the camera app).
# Built with the pinned NDK against the platform libc++ (std::__1) and the libraries of the port;
# the rodin libmicamera_aidl_provider.so is only a link input. ABI and plan: docs/micam-adapter.md.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2slte jobs=4 port='' out_dir=''
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--output|--jobs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/micam_adapter_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            echo '  The port defaults to out/port/DEVICE-lineage, else out/port/DEVICE.'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies camera build
if [[ -z $port ]]; then
    port="$HYOS_OUT_DIR/port/$device-lineage"
    [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device"
fi
port=$(readlink -m -- "$port")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/micam-adapter/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/micam_adapter"
media="$HYOS_TOOLS_DIR/camera-hyos/src/system/media/camera/include"
camhw="$HYOS_TOOLS_DIR/camera-hyos/src/hardware/samsung/aidl/camera/libhardware_headers/include"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
# The rodin files (blobs/rodin recipe, copied into out/blobs/rodin by scripts/blobs.sh fetch rodin).
rodin=$(bash "$root/scripts/blobs.sh" path rodin 2>/dev/null) || {
    echo 'Error: rodin blobs missing or outdated: run bash scripts/blobs.sh fetch rodin.' >&2; exit 1;
}
rodin_version=$(sed -n 's/^HYPEROS=//p' "$rodin/device-blob.conf")
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_CAMERA_API"
mkdir -p "$out_dir/logs" "$objects"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: MIVI adapter build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Inputs: the pinned camera3 and camera metadata headers (fetched by scripts/camera_build.sh), the
# libhardware, liblog and binder NDK headers of the audio base, the port and the rodin blobs.
[[ -f $media/system/camera_metadata.h && -f $camhw/hardware/camera_common.h ]] || {
    echo 'Error: camera headers missing; run scripts/camera_build.sh first.' >&2; exit 1;
}
for header in "$base/system/logging/liblog/include/log/log.h" \
              "$base/hardware/libhardware/include/hardware/hardware.h" \
              "$base/system/core/libsystem/include/system/camera.h" \
              "$base/system/core/libcutils/include/cutils/compiler.h" \
              "$base/frameworks/native/libs/binder/ndk/include_platform/android/binder_manager.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
[[ -d $vendorlib && -d $system/lib64 ]] || { echo "Error: port not found: $port" >&2; exit 1; }
[[ -f $rodin/vendor/lib64/libmicamera_aidl_provider.so ]] || {
    echo "Error: libmicamera_aidl_provider.so missing in $rodin (blobs/rodin/proprietary-files.txt)." >&2; exit 1;
}

# 2. Host tests: virtual slot order of the ABI header against the rodin vtables, and the
# configuration parser on the shipped hyos_micam.conf.
step host-test g++ -std=c++20 -Wall -Werror -I "$module/include" -o "$out_dir/vtable_slots" \
    "$module/tests/vtable_slots.cpp"
step host-test-run "$out_dir/vtable_slots"
step config-test g++ -std=c++20 -Wall -Wextra -Werror -Wno-unused-parameter -I "$media" \
    -I "$base/system/core/libcutils/include" -I "$base/system/logging/liblog/include" \
    -o "$out_dir/config_test" "$module/tests/config_test.cpp" "$module/src/config.cpp"
step config-test-run "$out_dir/config_test" "$module/hyos_micam.conf" "$out_dir/config_test.conf"
step misys-test g++ -std=c++20 -Wall -Wextra -Werror -o "$out_dir/misys_files_test" \
    "$module/tests/misys_files_test.cpp" "$module/service/misys_files.cpp"
rm -rf -- "${out_dir:?}/misys-scratch"
step misys-test-run "$out_dir/misys_files_test" "$out_dir/misys-scratch"
rm -rf -- "${out_dir:?}/misys-scratch"

# 3. Link inputs.
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$vendorlib/libc++.so" "$vendorlib/libhardware.so" "$vendorlib/libcutils.so" "$system/lib64/libcamera_metadata.so"
    "$system/lib64/liblog.so" "$system/lib64/libnativewindow.so"
    "$system/lib64/libbinder_ndk.so" "$rodin/vendor/lib64/libmicamera_aidl_provider.so"
    "$rodin/vendor/lib64/libcom.xiaomi.metadatautils.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
# rodin's libui for the service (its GraphicBuffer layout; installed in /vendor/lib64/mivi).
mkdir -p "$link/rodin-libui"
cp -p -- "$rodin/vendor/lib64/libui.so" "$link/rodin-libui/"
sha256sum "${inputs[@]}" "$rodin/vendor/lib64/libui.so" > "$out_dir/logs/link-inputs.sha256"

# 4. Build.
# The LineageOS camera3 headers first: they replace the AOSP hardware/camera_common.h.
includes="$camhw;$media;$base/hardware/libhardware/include;$base/system/core/libsystem/include"
includes+=";$base/system/logging/liblog/include;$base/system/core/libcutils/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_platform"
step configure cmake -S "$root/configs/micam-adapter" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang++" \
    -DMICAM_SOURCE_DIR="$module" -DMICAM_LINK_DIR="$link" "-DMICAM_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
library="$objects/libmicamera_adapter.so"
service="$objects/hyos_micam_service"
probe="$objects/hyos_micam_probe"
custom="$objects/libmialgoengine_custom.so"
misys="$objects/hyos_misys_service"

# 5. Static audit: architecture, no NDK runtime or search path, the exact exports the framework
# looks up, and every platform symbol exported by the port (or the rodin provider library).
for binary in "$library" "$service" "$probe" "$misys"; do
    header=$("$tc/bin/llvm-readelf" -h "$binary")
    [[ $header == *ELF64* && $header == *AArch64* ]] || { echo "Error: $binary is not ARM64." >&2; exit 1; }
    dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
    # The service alone has a RUNPATH: the directory of rodin's libui.
    [[ $binary == "$service" ]] && dynamic=$(grep -v 'Library runpath: \[/vendor/lib64/mivi\]$' <<< "$dynamic")
    [[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
        echo "Error: NDK shared runtime or search path in $binary." >&2; exit 1;
    }
done
"$tc/bin/llvm-readelf" -d "$library" | grep -q 'Library soname: \[libmicamera_adapter.so\]' || {
    echo 'Error: wrong SONAME.' >&2; exit 1;
}
exports=$("$tc/bin/llvm-nm" -D --defined-only "$library" | awk '{print $3}')
core_import=$("$tc/bin/llvm-nm" -D --undefined-only "$rodin/vendor/lib64/libmicamera_hal_core.so" | \
    awk '{print $2}' | grep -E '^_Z.*getAdapterProviderInstance' | sed 's/@.*//')
for symbol in GetInstance "$core_import"; do
    grep -qxF -- "$symbol" <<< "$exports" || { echo "Error: $symbol not exported." >&2; exit 1; }
done
# Anything else exported would be a hidden-visibility mistake.
extra=$(grep -vxE "GetInstance|$core_import" <<< "$exports" || true)
[[ -z $extra ]] || { echo "Error: unexpected exports:" >&2; echo "$extra" >&2; exit 1; }
# The service loads rodin's libui first (NEEDED order), so every libui.so in the process is it.
"$tc/bin/llvm-readelf" -d "$service" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | head -n 1 | grep -qx libui.so || {
    echo 'Error: libui.so is not the first NEEDED of hyos_micam_service.' >&2; exit 1;
}
# The service carries the rodin libprocessgroup entry point that libcameraopt.so imports.
"$tc/bin/llvm-nm" -D --defined-only "$service" | awk '{print $3}' | grep -qx SetTaskProfiles || {
    echo 'Error: hyos_micam_service does not export SetTaskProfiles.' >&2; exit 1;
}
# The engine customization library exports GetInstance only.
[[ $("$tc/bin/llvm-nm" -D --defined-only "$custom" | awk '{print $3}') == GetInstance ]] || {
    echo "Error: libmialgoengine_custom.so must export GetInstance only." >&2; exit 1;
}
# libc/libm/libdl: the API stubs of the NDK sysroot (the runtime APEX of the port stays packed);
# the probe also takes the adapter exports.
bionic="$tc/sysroot/usr/lib/aarch64-linux-android/$HYOS_CAMERA_API"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$link"/*.so "$library" "$bionic"/lib{c,m,dl}.so | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$library" "$service" "$probe" "$custom" "$misys" | \
    awk '$7 == "UND" && ($5 == "GLOBAL" || $5 == "WEAK") && $8 != "" { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" \
    > "$out_dir/logs/symbols-missing.txt"
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the port/rodin libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication (not installed by any port module yet: the device test is manual, see the doc).
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/lib64" "$published/vendor/bin/hw" "$published/vendor/etc"
cp -- "$library" "$custom" "$published/vendor/lib64/"
cp -- "$service" "$misys" "$published/vendor/bin/hw/"
# The session probe is a test tool: outside vendor/, never installed by the port.
mkdir -p "$published/test"
cp -- "$probe" "$published/test/"
cp -- "$module/hyos_micam.conf" "$published/vendor/etc/"
{
    printf 'libmicamera_adapter.so, libmialgoengine_custom.so, hyos_micam_service, hyos_misys_service: HyOS990 Exynos MIVI adapter\n'
    printf '(modules/exynos990/micam_adapter, At30c), GPL-3.0-or-later, written from the binary analysis\n'
    printf 'of the Xiaomi MIVI framework of the rodin HyperOS %s (docs/micam-adapter.md).\n' "$rodin_version"
    printf 'Headers: AOSP system/media camera metadata, liblog and binder NDK (Apache-2.0):\n'
    for project in "${HYOS_CAMERA_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/micam_adapter_build.sh against the port libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/micam_adapter_build.sh" "$root/scripts/dependencies.sh" \
        "$root/configs/micam-adapter/CMakeLists.txt"
    find "$module" -type f -not -path '*/tools/*' -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'MIVI adapter built: %s\n' "$published"
