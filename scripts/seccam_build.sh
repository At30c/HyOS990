#!/usr/bin/env bash
# HyOS990: builds libhyos_secure_camera.so (modules/exynos990/seccam), the second camera provider that
# hyos_micam_service loads to serve the Samsung secure face camera (HAL camera 5) as
# ICameraProvider/internal/1. Sources and frozen AIDL interfaces: HYOS_SECCAM_SOURCE_PROJECTS and
# HYOS_SECCAM_AIDL in scripts/dependencies.sh (camera group). Structure of scripts/fingerprint_hal_build.sh.
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2s jobs=4 port='' out_dir=''
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--output|--jobs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/seccam_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies camera build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/seccam/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/seccam"
sources="$HYOS_TOOLS_DIR/seccam-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_CAMERA_API"
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: secure camera build in progress.' >&2; exit 1; }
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
    git -C "$temporary" fetch -q --depth=1 --filter=blob:none origin "$commit"
    git -C "$temporary" sparse-checkout init --cone
    git -C "$temporary" sparse-checkout set -- "$@"
    git -C "$temporary" checkout -q --detach "$commit"
    mkdir -p "${dest%/*}"; mv -- "$temporary" "$dest"
)

# 1. Sources.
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
   -f $hw/common/support/NativeHandle.cpp && -f $sources/system/libfmq/include/fmq/AidlMessageQueue.h &&
   -f $sources/frameworks/native/libs/ui/include/ui/GraphicBufferMapper.h &&
   -f $module/src/secure_provider.cpp ]] || { echo 'Error: secure camera sources incomplete.' >&2; exit 1; }
for header in "$base/hardware/libhardware/include/hardware/hardware.h" \
              "$base/system/logging/liblog/include/android/log.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. Frozen AIDL interfaces (NDK headers; the vendor libraries are linked) and the patched CameraModule.
rm -rf -- "$out_dir/generated" "$out_dir/patched"; mkdir -p "$out_dir/generated/"{include,src} "$out_dir/patched"
imports=()
for entry in "${HYOS_SECCAM_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    imports+=(-I "$hw/$dir")
done
for entry in "${HYOS_SECCAM_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    [[ $(tail -n 1 "$hw/$dir/.hash") == "$hash" ]] || { echo "Error: frozen AIDL hash of $package differs." >&2; exit 1; }
    mapfile -d '' -t files < <(find "$hw/$dir/${package//.//}" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
    step "generate-$package" android-aidl --lang=ndk --structured --stability=vintf \
        --version="$version" --hash="$hash" --min_sdk_version="$HYOS_CAMERA_API" "${imports[@]}" \
        -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
done
# The HIDL graphics common types libui's GraphicTypes.h includes (headers only), with the hidl-gen of the
# audio host build, as scripts/graphics_build.sh does.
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
cp -- "$hw/camera/common/default/CameraModule.cpp" "$hw/camera/common/default/HandleImporter.cpp" "$out_dir/patched/"
cp -- "$samsung/aidl/camera/device/CameraDeviceSession.cpp" "$out_dir/patched/"
# hardware/camera.h (AOSP, only in libhardware) includes "camera_common.h" relative to itself: next to the
# Samsung camera_common.h and camera3.h it takes the Samsung one (set_torch_mode_strength).
mkdir -p "$out_dir/patched/include/hardware"
cp -- "$base/hardware/libhardware/include/hardware/camera.h" "$out_dir/patched/include/hardware/"
cp -- "$samsung/aidl/camera/libhardware_headers/include/hardware/"camera{_common,3}.h "$out_dir/patched/include/hardware/"
for patch in "$module"/patches/*.patch; do
    step "patch-${patch##*/}" patch -d "$out_dir/patched" -p4 -i "$patch"
done

# 3. Link inputs: the vendor NDK interface libraries and helpers, rodin's libui (the one hyos_micam_service
# loads first, so GraphicBufferMapper resolves to it in the process), the system LLNDK libraries.
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
rodin=$(bash "$root/scripts/blobs.sh" path rodin 2>/dev/null) || {
    echo 'Error: rodin blobs missing: run bash scripts/blobs.sh fetch rodin.' >&2; exit 1;
}
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=()
for lib in android.hardware.camera.provider-V2-ndk android.hardware.camera.device-V2-ndk \
           android.hardware.camera.common-V1-ndk android.hardware.common-V2-ndk android.hardware.common.fmq-V1-ndk \
           android.hardware.graphics.common-V7-ndk libfmq libbase libcutils libutils libhardware libc++; do
    inputs+=("$vendorlib/$lib.so")
done
inputs+=("$rodin/vendor/lib64/libui.so" "$system/lib64/libcamera_metadata.so" "$system/lib64/libbinder_ndk.so"
    "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build.
fn="$sources/frameworks/native"
includes="$out_dir/patched/include;$out_dir/generated/include;$hw/camera/common/default/include;$samsung/aidl/camera/common/include_samsung"
includes+=";$samsung/aidl/camera/device;$samsung/aidl/camera/libhardware_headers/include;$hw/common/support/include"
includes+=";$sources/system/media/camera/include;$sources/system/media/private/camera/include"
includes+=";$sources/system/libfmq/include;$sources/system/libfmq/base;$sources/system/libbase/include"
includes+=";$fn/libs/ui/include;$fn/libs/ui/include_types;$fn/libs/gralloc/types/include;$fn/libs/nativebase/include"
includes+=";$fn/libs/nativewindow/include;$fn/libs/arect/include;$fn/libs/math/include"
includes+=";$base/hardware/libhardware/include;$base/system/core/libcutils/include;$base/system/core/libutils/include"
includes+=";$base/system/core/libsystem/include;$base/system/logging/liblog/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
includes+=";$base/frameworks/native/libs/binder/ndk/include_ndk"
includes+=";$out_dir/generated/hidl;$base/system/libhidl/base/include;$base/system/libhidl/transport/include;$base/system/libhwbinder/include"
step configure cmake -S "$root/configs/seccam" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang++" \
    -DSECCAM_SOURCE_DIR="$module" -DSECCAM_PATCHED_DIR="$out_dir/patched" -DSECCAM_HW="$hw" \
    -DSECCAM_SAMSUNG="$samsung" -DSECCAM_LINK_DIR="$link" "-DSECCAM_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
library="$objects/libhyos_secure_camera.so"

# 5. Checks: ARM64, no search path or NDK runtime, every DT_NEEDED in the port, the entry point exported.
header=$("$tc/bin/llvm-readelf" -h "$library")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the library is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$library")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the library.' >&2; exit 1;
}
while IFS= read -r name; do
    case $name in libc.so|libm.so|libdl.so) continue ;; esac
    [[ -f $vendorlib/$name || -f $system/lib64/$name || $name == libui.so ]] || {
        echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1;
    }
done < <(printf '%s\n' "$dynamic" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
"$tc/bin/llvm-readelf" --dyn-syms --wide "$library" | grep -q ' hyos_secure_camera_start$' || {
    echo 'Error: hyos_secure_camera_start is not exported.' >&2; exit 1;
}

# 6. Publish.
published="$out_dir/result.$(date +%Y%m%dT%H%M%S)"
mkdir -p "$published/vendor/lib64"
cp -p -- "$library" "$published/vendor/lib64/"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum) > "$published/SHA256SUMS"
ln -sfn -- "${published##*/}" "$out_dir/current"
printf 'Secure camera provider: %s\n' "$published/vendor/lib64/libhyos_secure_camera.so"
