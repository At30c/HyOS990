#!/usr/bin/env bash
# HyOS990: builds the HyOS990 Wi-Fi Display source session service (modules/exynos990/wfd), the
# vendor.qti.hardware.wifidisplaysession_aidl V1 service the HyperOS wfdservice64 needs for Miracast,
# with the pinned NDK/AIDL against the vendor of the port. By At30c, GPL-3.0-or-later. The AIDL
# declarations are our own reconstruction (modules/exynos990/wfd/aidl); android.hardware.common
# (NativeHandle) is fetched from the LineageOS hardware/interfaces tree at a pinned commit.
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
            echo 'Usage: bash scripts/wfd_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies wfd build
if [[ -z $port ]]; then
    port="$HYOS_OUT_DIR/port/$device"
    [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device-lineage"
fi
port=$(readlink -m -- "$port")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/wfd/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/wfd"
sources="$HYOS_TOOLS_DIR/wfd-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_WFD_API"
artifact=bin/hw/vendor.qti.hardware.wifidisplaysession-service.hyos990
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: WFD build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Pinned partial checkouts (same method as scripts/bootctl_build.sh).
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
for project in "${HYOS_WFD_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
common="$sources/hardware/interfaces/common/aidl/aidl_api/android.hardware.common/$HYOS_WFD_COMMON_AIDL_VERSION"
[[ -f $common/android/hardware/common/NativeHandle.aidl && -f $module/service.cpp &&
   -f $sources/system/libbase/include/android-base/logging.h ]] || {
    echo 'Error: WFD sources incomplete.' >&2; exit 1;
}
for header in "$base/system/logging/liblog/include/android/log.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. NDK code: our session interface (compiled in) and android.hardware.common (headers only).
mapfile -d '' -t files < <(find "$module/aidl" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
mapfile -d '' -t commons < <(find "$common" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
rm -rf -- "$out_dir/generated" "$out_dir/generated-common"
mkdir -p "$out_dir/generated/"{include,src} "$out_dir/generated-common/"{include,src}
step generate-aidl android-aidl --lang=ndk --structured --stability=vintf \
    --version="$HYOS_WFD_AIDL_VERSION" --hash="$HYOS_WFD_AIDL_HASH" \
    --min_sdk_version="$HYOS_WFD_API" -I "$module/aidl" -I "$common" \
    -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
step generate-common android-aidl --lang=ndk --structured --stability=vintf \
    --version="$HYOS_WFD_COMMON_AIDL_VERSION" --hash="$(tail -n 1 "$common/.hash")" \
    --min_sdk_version="$HYOS_WFD_API" -I "$common" \
    -h "$out_dir/generated-common/include" -o "$out_dir/generated-common/src" "${commons[@]}"

# 3. Link inputs: libbase/libc++ and android.hardware.common of the vendor, LLNDK from the system.
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$vendorlib/libbase.so" "$vendorlib/libc++.so" "$vendorlib/libcutils.so" "$vendorlib/libutils.so"
        "$vendorlib/android.hardware.common-V2-ndk.so"
        "$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build. The vendor libbase of Android 17 has the newer API: android-15 libbase headers first.
includes="$sources/system/libbase/include;$base/system/logging/liblog/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
includes+=";$out_dir/generated-common/include"
hal_includes="$base/hardware/libhardware/include;$base/system/media/audio/include"
hal_includes+=";$base/system/core/libcutils/include;$base/system/core/libsystem/include"
step configure cmake -S "$root/configs/wfd" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_WFD_API-clang++" \
    -DWFD_SOURCE_DIR="$module" -DWFD_GENERATED_DIR="$out_dir/generated" \
    -DWFD_LINK_DIR="$link" "-DWFD_INCLUDE_DIRS=$includes" \
    "-DWFD_AUDIO_HAL_INCLUDE_DIRS=$hal_includes"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/${artifact##*/}"
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the service is not ARM64.' >&2; exit 1; }
audio_hal="$objects/audio.wfd.default.so"
header=$("$tc/bin/llvm-readelf" -h "$audio_hal")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the audio HAL module is not ARM64.' >&2; exit 1; }
"$tc/bin/llvm-readelf" --dyn-syms --wide "$audio_hal" | grep -q ' HMI$' || {
    echo 'Error: the audio HAL module does not export HAL_MODULE_INFO_SYM (HMI).' >&2; exit 1;
}
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the service.' >&2; exit 1;
}

# 5. Static audit: every DT_NEEDED in the vendor/system of the port and every undefined symbol
# exported by them.
needed=()
while IFS= read -r name; do
    found=''
    for dir in "$vendorlib" "$system/lib64" "$system/apex/com.android.runtime/lib64/bionic"; do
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
# Bionic (libc/libm/libdl) lives in the runtime APEX; its symbols are not audited here.
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" | \
    grep -E '^_ZN(K)?(7android4base|7android|4aidl|3ndk|NSt3__1)|^A(Binder|Parcel|Status|ServiceManager|IBinder)|^__android_log' \
    > "$out_dir/logs/symbols-missing.txt" || true
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the vendor/system libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication: binary, RC and VINTF fragment, audio HAL module and its audio policy module.
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/bin/hw" "$published/vendor/etc/init" "$published/vendor/etc/vintf/manifest" \
    "$published/vendor/lib64/hw"
cp -- "$audio_hal" "$published/vendor/lib64/hw/"
cp -- "$module/audio_hal/wfd_audio_policy_configuration.xml" "$published/vendor/etc/"
cp -- "$binary" "$published/vendor/$artifact"
cp -- "$module/vendor.qti.hardware.wifidisplaysession-service.hyos990.rc" "$published/vendor/etc/init/"
cp -- "$module/vendor.qti.hardware.wifidisplaysession-service.hyos990.xml" "$published/vendor/etc/vintf/manifest/"
{
    printf 'vendor.qti.hardware.wifidisplaysession-service.hyos990: HyOS990 Wi-Fi Display source session\n'
    printf '(modules/exynos990/wfd), by At30c, GPL-3.0-or-later. Interface declarations reconstructed for\n'
    printf 'interoperability with the HyperOS wfdservice64; android.hardware.common from:\n'
    for project in "${HYOS_WFD_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/wfd_build.sh against the port vendor libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/wfd_build.sh" "$root/scripts/dependencies.sh" "$root/configs/wfd/CMakeLists.txt"
    find "$module" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'WFD session service built: %s\n' "$published"
