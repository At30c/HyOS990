#!/usr/bin/env bash
# HyOS990: rebuilds the LineageOS Samsung AIDL camera provider (android.hardware.camera.provider-service.samsung) of an
# Exynos 9611 device for the Samsung face unlock (modules/exynos9611/camera_provider, docs/face-unlock.md): the Samsung
# session keys merged into android.request.availableSessionKeys (the HyperOS cameraserver passes the HAL only those)
# and no CPU usage on the protected output buffers of the secure face shot modes. One self-contained executable: the
# provider, the device and session classes and the camera common helpers, so it does not depend on the ABI of the
# vendor's camera.device-impl.samsung.so. Sources: the pinned projects of the secure camera provider
# (HYOS_SECCAM_SOURCE_PROJECTS); AIDL: HYOS_CAMERA_PROVIDER_AIDL (the V1 interfaces the LineageOS 9611 vendor ships).
# Board options of the device tree (samsungCameraVars): CAMERA_PROVIDER_FLAGS in the module's flags-<device>.txt.
# Structure of scripts/seccam_build.sh. By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=f41 jobs=4 port='' out_dir=''
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--output|--jobs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/camera_provider_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies camera build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/camera-provider/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos9611/camera_provider"
flags_file="$module/flags-$device.txt"
[[ -f $flags_file ]] || { echo "Error: no board options for $device ($flags_file)." >&2; exit 1; }
sources="$HYOS_TOOLS_DIR/seccam-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_CAMERA_API"
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: camera provider build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}
fetch() (
    path=$1 url=$2 commit=$3; shift 3
    dest="$sources/$path"
    if [[ -d $dest/.git ]]; then
        [[ $(git -C "$dest" rev-parse HEAD) == "$commit" && $(git -C "$dest" remote get-url origin) == "$url" &&
           -z $(git -C "$dest" status --porcelain --untracked-files=all) ]] || {
            echo "Error: $dest diverges from the pinned commit; remove it to fetch again." >&2; exit 1
        }
        git -C "$dest" sparse-checkout set -- "$@"
        exit 0
    fi
    temporary="$dest.tmp.$$"
    rm -rf -- "$temporary"; mkdir -p "$temporary"
    git -C "$temporary" init -q
    git -C "$temporary" remote add origin "$url"
    git -C "$temporary" config remote.origin.promisor true
    git -C "$temporary" config remote.origin.partialclonefilter blob:none
    git -C "$temporary" -c http.version=HTTP/1.1 fetch -q --depth 1 --filter=blob:none origin "$commit"
    git -C "$temporary" sparse-checkout init --cone
    git -C "$temporary" sparse-checkout set -- "$@"
    git -C "$temporary" checkout -q --detach "$commit"
    mkdir -p "${dest%/*}"; mv -- "$temporary" "$dest"
)

# 1. Sources (shared with scripts/seccam_build.sh, same pins).
exec 8> "$sources/.sources.lock"
flock 8
for project in "${HYOS_SECCAM_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
hw="$sources/hardware/interfaces"
samsung="$sources/hardware/samsung"
[[ -f $hw/camera/common/default/CameraModule.cpp && -f $samsung/aidl/camera/device/CameraDeviceSession.cpp &&
   -f $samsung/aidl/camera/provider/CameraProvider.cpp && -f $samsung/aidl/camera/provider/service.cpp &&
   -f $hw/common/support/NativeHandle.cpp && -f $sources/system/libfmq/include/fmq/AidlMessageQueue.h ]] ||
    { echo 'Error: camera provider sources incomplete.' >&2; exit 1; }
for header in "$base/hardware/libhardware/include/hardware/hardware.h" \
              "$base/system/logging/liblog/include/android/log.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. Frozen AIDL interfaces (NDK headers; the vendor libraries are linked) and the patched sources.
rm -rf -- "$out_dir/generated" "$out_dir/patched"; mkdir -p "$out_dir/generated/"{include,src} "$out_dir/patched"
imports=()
for entry in "${HYOS_CAMERA_PROVIDER_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    imports+=(-I "$hw/$dir")
done
for entry in "${HYOS_CAMERA_PROVIDER_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    [[ $(tail -n 1 "$hw/$dir/.hash") == "$hash" ]] || { echo "Error: frozen AIDL hash of $package differs." >&2; exit 1; }
    mapfile -d '' -t files < <(find "$hw/$dir/${package//.//}" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
    step "generate-$package" android-aidl --lang=ndk --structured --stability=vintf \
        --version="$version" --hash="$hash" --min_sdk_version="$HYOS_CAMERA_API" "${imports[@]}" \
        -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
done
# The HIDL graphics common types libui's GraphicTypes.h includes (headers only), with the hidl-gen of the audio host
# build, as scripts/seccam_build.sh does.
generator=''
for g in "$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen" "$HYOS_OUT_DIR"/audio/*/host-clang/hidl-gen; do
    [[ -x $g ]] && { generator=$g; break; }
done
if [[ -z $generator ]]; then
    step hidl-gen-host bash "$root/scripts/audio_build.sh" "$device" --stage host --jobs "$jobs"
    generator="$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen"
fi
[[ -x $generator ]] || { echo 'Error: hidl-gen missing.' >&2; exit 1; }
mkdir -p "$out_dir/generated/hidl"
for package in android.hidl.base@1.0 android.hardware.graphics.common@1.0 android.hardware.graphics.common@1.1 \
    android.hardware.graphics.common@1.2; do
    step "hidl-${package//@/_}" "$generator" -Lc++-headers -o "$out_dir/generated/hidl" \
        -r "android.hardware:$hw" -r "android.hidl:$base/system/libhidl/transport" "$package"
done
cp -- "$hw/camera/common/default/CameraModule.cpp" "$hw/camera/common/default/HandleImporter.cpp" \
    "$samsung/aidl/camera/device/CameraDeviceSession.cpp" "$out_dir/patched/"
# hardware/camera.h (AOSP, only in libhardware) includes "camera_common.h" relative to itself: next to the
# Samsung camera_common.h and camera3.h it takes the Samsung one.
mkdir -p "$out_dir/patched/include/hardware"
cp -- "$base/hardware/libhardware/include/hardware/camera.h" "$out_dir/patched/include/hardware/"
cp -- "$samsung/aidl/camera/libhardware_headers/include/hardware/"camera{_common,3}.h "$out_dir/patched/include/hardware/"
for patch in "$module"/patches/*.patch; do
    step "patch-${patch##*/}" patch -d "$out_dir/patched" -p4 -i "$patch"
done

# 3. Link inputs: the vendor NDK interface libraries and helpers, the system LLNDK libraries.
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=()
for lib in android.hardware.camera.provider-V1-ndk android.hardware.camera.device-V1-ndk \
           android.hardware.camera.common-V1-ndk android.hardware.common-V2-ndk android.hardware.common.fmq-V1-ndk \
           android.hardware.graphics.common-V7-ndk libfmq libbase libcutils libutils libhardware libui libgralloctypes \
           libhidlbase libc++; do
    inputs+=("$vendorlib/$lib.so")
done
inputs+=("$system/lib64/libcamera_metadata.so" "$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build.
fn="$sources/frameworks/native"
includes="$out_dir/patched/include;$out_dir/generated/include;$hw/camera/common/default/include;$samsung/aidl/camera/common/include_samsung"
includes+=";$samsung/aidl/camera/device;$samsung/aidl/camera/provider;$samsung/aidl/camera/libhardware_headers/include"
includes+=";$hw/common/support/include;$sources/system/media/camera/include;$sources/system/media/private/camera/include"
includes+=";$sources/system/libfmq/include;$sources/system/libfmq/base;$sources/system/libbase/include"
includes+=";$fn/libs/ui/include;$fn/libs/ui/include_types;$fn/libs/gralloc/types/include;$fn/libs/nativebase/include"
includes+=";$fn/libs/nativewindow/include;$fn/libs/arect/include;$fn/libs/math/include"
includes+=";$base/hardware/libhardware/include;$base/system/core/libcutils/include;$base/system/core/libutils/include"
includes+=";$base/system/core/libsystem/include;$base/system/logging/liblog/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
includes+=";$base/frameworks/native/libs/binder/ndk/include_ndk"
includes+=";$out_dir/generated/hidl;$base/system/libhidl/base/include;$base/system/libhidl/transport/include;$base/system/libhwbinder/include"
defines=$(grep -vE '^[[:space:]]*(#|$)' "$flags_file" | tr '\n' ';')
step configure cmake -S "$root/configs/camera-provider" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang++" \
    -DPROVIDER_PATCHED_DIR="$out_dir/patched" -DPROVIDER_HW="$hw" -DPROVIDER_SAMSUNG="$samsung" \
    -DPROVIDER_LINK_DIR="$link" "-DPROVIDER_INCLUDE_DIRS=$includes" "-DPROVIDER_DEFINES=$defines"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/android.hardware.camera.provider-service.samsung"

# 5. Checks: ARM64, no search path or NDK runtime, every DT_NEEDED in the port.
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the provider is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the provider.' >&2; exit 1;
}
while IFS= read -r name; do
    case $name in libc.so|libm.so|libdl.so) continue ;; esac
    [[ -f $vendorlib/$name || -f $system/lib64/$name ]] || { echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1; }
done < <(printf '%s\n' "$dynamic" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')

# 6. Publish.
published="$out_dir/result.$(date +%Y%m%dT%H%M%S)"
mkdir -p "$published/vendor/bin/hw"
cp -p -- "$binary" "$published/vendor/bin/hw/"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
{
    printf 'LineageOS hardware/samsung aidl/camera (provider, device) and hardware/interfaces camera/common/default,\n'
    printf 'Apache-2.0, The LineageOS Project and The Android Open Source Project; patches: modules/exynos9611/camera_provider.\n'
    for project in "${HYOS_SECCAM_SOURCE_PROJECTS[@]}"; do IFS='|' read -r path url commit _ <<< "$project"; printf '%s %s %s\n' "$path" "$url" "$commit"; done
    printf 'board options: %s\n' "$defines"
} > "$published/ORIGIN.txt"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum) > "$published/SHA256SUMS"
ln -sfn -- "${published##*/}" "$out_dir/current"
printf 'Camera provider: %s\n' "$published/vendor/bin/hw/android.hardware.camera.provider-service.samsung"
