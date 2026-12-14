#!/usr/bin/env bash
# HyOS990: builds the HyOS990 camera module wrapper (modules/exynos990/camera, camera.unihal) with
# the pinned NDK against the vendor/system libraries of the port. By At30c, GPL-3.0-or-later.
# The wrapper is loaded first by the LineageOS Samsung camera provider, forwards to the Samsung
# HAL3 module and adds the Xiaomi camera vendor tags read by the HyperOS camera app. Headers: the
# LineageOS Samsung camera3 libhardware headers (Apache-2.0) and AOSP system/media camera metadata
# (Apache-2.0), fetched at pinned commits; libhardware/libcutils/liblog headers from the audio base.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2s port='' out_dir='' config_path='' sources_only=false
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --sources-only) sources_only=true; shift ;;
        --port-dir|--output|--config-path)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --config-path) config_path=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/camera_build.sh [DEVICE] [--port-dir DIR] [--output DIR] [--config-path PATH] [--sources-only]'
            echo '  --sources-only fetches the pinned header sources (also used by scripts/micam_adapter_build.sh) and stops.'
            echo '  --config-path builds a test variant that reads its configuration from PATH.'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ -z $config_path || $config_path =~ ^/[A-Za-z0-9_./-]+$ ]] || { echo 'Error: invalid --config-path.' >&2; exit 2; }
hyos_check_dependencies camera build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/camera/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/camera"
sources="$HYOS_TOOLS_DIR/camera-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_CAMERA_API"
artifact=lib64/hw/camera.unihal.default.so
mkdir -p "$out_dir/logs" "$sources" "$objects"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: camera build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Pinned partial checkouts (same method as scripts/vibrator_build.sh).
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
exec 8> "$sources/.sources.lock"
flock 8
for project in "${HYOS_CAMERA_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
camhw="$sources/hardware/samsung/aidl/camera/libhardware_headers/include"
media="$sources/system/media/camera/include"
[[ -f $camhw/hardware/camera_common.h && -f $media/system/camera_metadata.h && -f $module/camera_wrapper.c ]] || {
    echo 'Error: camera sources incomplete.' >&2; exit 1;
}
for header in "$base/hardware/libhardware/include/hardware/hardware.h" \
              "$base/system/core/libcutils/include/cutils/native_handle.h" \
              "$base/system/core/libsystem/include/system/camera.h" \
              "$base/system/logging/liblog/include/android/log.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done
if [[ $sources_only == true ]]; then
    printf 'Camera header sources ready in %s\n' "$sources"
    exit 0
fi

# 2. Link inputs: LLNDK libraries of the system (the provider links the same libcamera_metadata).
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$system/lib64/libcamera_metadata.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"
[[ -f $port/fs/vendor/lib64/hw/camera.exynos990.so ]] || {
    echo 'Error: the port vendor has no camera.exynos990.so to wrap.' >&2; exit 1;
}

# 3. Build: the camera3 headers of the LineageOS device config (only usage_64bit, see
# device/samsung/universal9830-common device-common.mk), so the standard camera_module_t layout.
binary="$objects/${artifact##*/}"
defines=(-DCAMERA_64BIT_USAGE)
[[ -z $config_path ]] || defines+=("-DCONFIG_PATH=\"$config_path\"")
step build "$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang" -std=gnu11 -O2 -fPIC -shared \
    -Wall -Wextra -Werror -Wno-unused-parameter -fvisibility=hidden "${defines[@]}" \
    -I "$camhw" -I "$media" -I "$base/hardware/libhardware/include" \
    -I "$base/system/core/libcutils/include" -I "$base/system/core/libsystem/include" \
    -I "$base/system/logging/liblog/include" \
    -Wl,--no-undefined -Wl,--build-id=sha1 -Wl,-soname,camera.unihal.default.so \
    -o "$binary" "$module/camera_wrapper.c" "$module/logical_camera.c" "$link/libcamera_metadata.so" "$link/liblog.so" -ldl -lm
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the module is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* ]] || { echo 'Error: search path in the module.' >&2; exit 1; }
"$tc/bin/llvm-readelf" --dyn-syms --wide "$binary" | grep -q ' HMI$' || {
    echo 'Error: the module does not export HMI.' >&2; exit 1;
}

# 4. Static audit: every DT_NEEDED in the vendor/system of the port and every undefined
# libcamera_metadata/liblog symbol exported by them.
needed=()
while IFS= read -r name; do
    found=''
    for dir in "$port/fs/vendor/lib64" "$system/lib64" "$system/apex/com.android.runtime/lib64/bionic"; do
        [[ -f $dir/$name ]] || continue
        found="$dir/$name"; break
    done
    case $name in libc.so|libm.so|libdl.so) [[ -n $found ]] || continue ;; esac
    [[ -n $found ]] || { echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1; }
    needed+=("$found")
done < <(printf '%s\n' "$dynamic" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
"$tc/bin/llvm-readelf" --dyn-syms --wide "${needed[@]}" | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$binary" | \
    awk '$7 == "UND" && ($5 == "GLOBAL" || $5 == "WEAK") && $8 != "" { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" | \
    grep -E 'camera_metadata|^__android_log' > "$out_dir/logs/symbols-missing.txt" || true
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the vendor/system libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 5. Publication: module and configuration (a --config-path test build is published apart).
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/lib64/hw" "$published/vendor/etc"
cp -- "$binary" "$published/vendor/$artifact"
cp -- "$module/hyos_camera.conf" "$published/vendor/etc/"
{
    printf 'camera.unihal.default.so: HyOS990 camera module wrapper (modules/exynos990/camera), GPL-3.0-or-later,\n'
    printf 'built with the LineageOS Samsung camera3 headers and AOSP system/media headers (Apache-2.0):\n'
    for project in "${HYOS_CAMERA_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    [[ -z $config_path ]] || printf 'TEST BUILD: configuration read from %s.\n' "$config_path"
    printf 'Built by scripts/camera_build.sh (At30c) against the port system libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/camera_build.sh" "$root/scripts/dependencies.sh" "$module"/*.c "$module"/*.h "$module"/*.conf
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
name=current
[[ -z $config_path ]] || name=test
previous=$(readlink -- "$out_dir/$name" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/$name"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'Camera module wrapper built: %s\n' "$published"
