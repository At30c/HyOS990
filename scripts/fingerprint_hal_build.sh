#!/usr/bin/env bash
# HyOS990: builds the HyOS990 fingerprint HAL (modules/exynos990/fingerprint): the LineageOS Samsung
# AIDL fingerprint HAL (hardware/samsung aidl/fingerprint, Apache-2.0) with the HyperOS finger events
# and the Xiaomi IXiaomiFingerprint extension, with the pinned NDK/AIDL against the vendor of the
# port. By At30c, GPL-3.0-or-later. Not to be confused with scripts/fingerprint_seh.sh (test tools).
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
            echo 'Usage: bash scripts/fingerprint_hal_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies fingerprint-hal build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/fingerprint-hal/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/fingerprint"
sources="$HYOS_TOOLS_DIR/fingerprint-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_FPHAL_API"
artifact=bin/hw/android.hardware.biometrics.fingerprint-service.samsung
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: fingerprint HAL build in progress.' >&2; exit 1; }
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
for project in "${HYOS_FPHAL_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
hw="$sources/hardware/interfaces"
[[ -f $hw/biometrics/common/util/include/util/Util.h && -f $sources/system/libbase/include/android-base/logging.h &&
   -f $module/Session.cpp ]] || { echo 'Error: fingerprint HAL sources incomplete.' >&2; exit 1; }
for header in "$base/hardware/libhardware/include/hardware/fingerprint.h" \
              "$base/system/logging/liblog/include/android/log.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. NDK code of the frozen AIDL interfaces (headers used, the vendor libraries linked) and of the
# Xiaomi extension (compiled in).
rm -rf -- "$out_dir/generated"; mkdir -p "$out_dir/generated/"{include,src}
imports=()
for entry in "${HYOS_FPHAL_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    imports+=(-I "$hw/$dir")
done
for entry in "${HYOS_FPHAL_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    [[ $(tail -n 1 "$hw/$dir/.hash") == "$hash" ]] || { echo "Error: frozen AIDL hash of $package differs." >&2; exit 1; }
    mapfile -d '' -t files < <(find "$hw/$dir/${package//.//}" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
    step "generate-$package" android-aidl --lang=ndk --structured --stability=vintf \
        --version="$version" --hash="$hash" --min_sdk_version="$HYOS_FPHAL_API" "${imports[@]}" \
        -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
done
step generate-xiaomi android-aidl --lang=ndk --structured --stability=vintf \
    --version=1 --hash="$HYOS_FPHAL_XIAOMI_HASH" --min_sdk_version="$HYOS_FPHAL_API" -I "$module/aidl" \
    -h "$out_dir/generated/include" -o "$out_dir/generated/src" \
    "$module/aidl/vendor/xiaomi/hardware/fingerprintextension/IXiaomiFingerprint.aidl"

# 3. Link inputs from the port (LineageOS 24.0 vendor, no VNDK).
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$vendorlib/libbase.so" "$vendorlib/libc++.so" "$vendorlib/libhardware.so"
    "$vendorlib/android.hardware.biometrics.fingerprint-V4-ndk.so"
    "$vendorlib/android.hardware.biometrics.common-V4-ndk.so"
    "$vendorlib/android.hardware.keymaster-V4-ndk.so"
    "$vendorlib/android.hardware.biometrics.common.util.so"
    "$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build: android-15 libbase headers first (the Android 17 vendor libbase has the newer API).
includes="$sources/system/libbase/include;$hw/biometrics/common/util/include"
includes+=";$base/hardware/libhardware/include;$base/system/core/libcutils/include;$base/system/core/libsystem/include"
includes+=";$base/system/logging/liblog/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
step configure cmake -S "$root/configs/fingerprint-hal" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_FPHAL_API-clang++" \
    -DFP_SOURCE_DIR="$module" -DFP_GENERATED_DIR="$out_dir/generated" \
    -DFP_LINK_DIR="$link" "-DFP_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/${artifact##*/}"
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the HAL is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the HAL.' >&2; exit 1;
}

# 5. Static audit: libbase/AIDL/binder/log symbols must be exported by the port libraries.
needed=()
while IFS= read -r name; do
    found=''
    for dir in "$vendorlib" "$system/lib64"; do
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
    grep -E '^_ZN(K)?(7android4base|4aidl|3ndk|NSt3__1)|^A(Binder|Parcel|Status|ServiceManager|IBinder)|^__android_log|^hw_get_module' \
    > "$out_dir/logs/symbols-missing.txt" || true
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the vendor/system libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication.
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/bin/hw" "$published/vendor/etc/init" "$published/vendor/etc/vintf/manifest"
cp -- "$binary" "$published/vendor/$artifact"
cp -- "$module/android.hardware.biometrics.fingerprint-service.samsung.rc" "$published/vendor/etc/init/"
cp -- "$module/android.hardware.biometrics.fingerprint-service.samsung.xml" "$published/vendor/etc/vintf/manifest/"
{
    printf 'android.hardware.biometrics.fingerprint-service.samsung: HyOS990 fingerprint HAL\n'
    printf '(modules/exynos990/fingerprint), from the LineageOS Samsung AIDL fingerprint HAL\n'
    printf '(hardware/samsung aidl/fingerprint at c2813c5373cf59a4d739df4dd6944d69c8e0de24), Apache-2.0.\n'
    printf 'Frozen AIDL interfaces and libbase headers:\n'
    for project in "${HYOS_FPHAL_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/fingerprint_hal_build.sh (At30c) against the port vendor libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/fingerprint_hal_build.sh" "$root/scripts/dependencies.sh" \
        "$root/configs/fingerprint-hal/CMakeLists.txt"
    find "$module" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'Fingerprint HAL built: %s\n' "$published"
