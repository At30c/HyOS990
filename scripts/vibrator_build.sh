#!/usr/bin/env bash
# HyOS990: builds the HyOS990 vibrator HAL (modules/exynos990/vibrator, AIDL
# android.hardware.vibrator V2) for the Cirrus CS40L25 of the S20 family, with the pinned NDK/AIDL
# against the vendor of the port. By At30c, GPL-3.0-or-later. The HAL code starts from the
# LineageOS Samsung vibrator HAL and keeps Apache-2.0; the frozen AIDL interface is fetched from the
# LineageOS hardware/interfaces tree at a pinned commit.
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
            echo 'Usage: bash scripts/vibrator_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies vibrator build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/vibrator/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/vibrator"
sources="$HYOS_TOOLS_DIR/vibrator-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_VIBRATOR_API"
artifact=bin/hw/android.hardware.vibrator-service.samsung
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: vibrator build in progress.' >&2; exit 1; }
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
for project in "${HYOS_VIBRATOR_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
api="$sources/hardware/interfaces/vibrator/aidl/aidl_api/android.hardware.vibrator/$HYOS_VIBRATOR_AIDL_VERSION"
[[ -f $api/android/hardware/vibrator/IVibrator.aidl && -f $sources/system/libbase/include/android-base/logging.h &&
   -f $module/Vibrator.cpp ]] || { echo 'Error: vibrator sources incomplete.' >&2; exit 1; }
[[ $(tail -n 1 "$api/.hash") == "$HYOS_VIBRATOR_AIDL_HASH" ]] || {
    echo 'Error: frozen AIDL hash differs from the catalog.' >&2; exit 1;
}
for header in "$base/system/logging/liblog/include/android/log.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. NDK code of the frozen AIDL interface.
mapfile -d '' -t files < <(find "$api" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
rm -rf -- "$out_dir/generated"; mkdir -p "$out_dir/generated/"{include,src}
step generate-aidl android-aidl --lang=ndk --structured --stability=vintf \
    --version="$HYOS_VIBRATOR_AIDL_VERSION" --hash="$HYOS_VIBRATOR_AIDL_HASH" \
    --min_sdk_version="$HYOS_VIBRATOR_API" -I "$api" \
    -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
# The Xiaomi IVibratorExt (modules/exynos990/vibrator/aidl, VibratorExt.h), with the version and hash of the
# HyperOS client stub (miui-services.jar), which getInterfaceVersion/getInterfaceHash report.
step generate-ext-aidl android-aidl --lang=ndk --structured --stability=vintf \
    --version=1 --hash=c89ccddc3b6396de786662badc42594f02ee4957 \
    --min_sdk_version="$HYOS_VIBRATOR_API" -I "$module/aidl" \
    -h "$out_dir/generated/include" -o "$out_dir/generated/src" \
    "$module/aidl/vendor/hardware/vibratorfeature/IVibratorExt.aidl"

# 3. Link inputs: libbase/libc++ of the vendor (Android 17 vendor without VNDK) or of the VNDK APEX,
# LLNDK from the system.
vndk=''
for prop in "$port/fs/vendor/build.prop" "$port/fs/vendor/default.prop" "$port/fs/vendor/etc/build.prop"; do
    [[ -f $prop ]] || continue
    value=$(sed -n 's/^ro\.vndk\.version=//p' "$prop" | tail -n 1)
    [[ -z $value ]] || vndk=$value
done
[[ -z $vndk || $vndk =~ ^[0-9]+$ ]] || { echo 'Error: invalid ro.vndk.version in the port vendor.' >&2; exit 1; }
[[ -z $vndk ]] || { echo "Error: VNDK $vndk vendor; this HAL targets the LineageOS 24.0 vendor base." >&2; exit 1; }
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vndklib="$port/fs/vendor/lib64"
[[ -f $vndklib/libbase.so && -f $vndklib/libc++.so ]] || { echo 'Error: no vendor libbase/libc++.' >&2; exit 1; }
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$vndklib/libbase.so" "$vndklib/libc++.so" "$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build. The vendor libbase of Android 17 has the newer API: android-15 libbase headers first.
includes="$sources/system/libbase/include;$base/system/logging/liblog/include"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
step configure cmake -S "$root/configs/vibrator" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_VIBRATOR_API-clang++" \
    -DVIBRATOR_SOURCE_DIR="$module" -DVIBRATOR_GENERATED_DIR="$out_dir/generated" \
    -DVIBRATOR_LINK_DIR="$link" "-DVIBRATOR_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/${artifact##*/}"
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the HAL is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the HAL.' >&2; exit 1;
}

# 5. Static audit: every DT_NEEDED in the vendor/system of the port and every undefined symbol
# exported by them.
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
# Bionic (libc/libm/libdl) lives in the runtime APEX; its symbols are not audited here.
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" | \
    grep -E '^_ZN(K)?(7android4base|4aidl|3ndk|NSt3__1)|^A(Binder|Parcel|Status|ServiceManager|IBinder)|^__android_log' \
    > "$out_dir/logs/symbols-missing.txt" || true
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the vendor/system libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication: binary, RC, VINTF fragment and the effect table.
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/bin/hw" "$published/vendor/etc/init" "$published/vendor/etc/vintf/manifest"
cp -- "$binary" "$published/vendor/$artifact"
cp -- "$module/android.hardware.vibrator-service.samsung.rc" "$published/vendor/etc/init/"
cp -- "$module/android.hardware.vibrator-service.samsung.xml" "$published/vendor/etc/vintf/manifest/"
cp -- "$module/hyos_haptics.conf" "$published/vendor/etc/"
# The IVibratorExt device probe, outside vendor/ (not installed).
mkdir -p "$published/test"
cp -- "$objects/hyos_vibrator_ext_probe" "$published/test/"
{
    printf 'android.hardware.vibrator-service.samsung: HyOS990 vibrator HAL (modules/exynos990/vibrator),\n'
    printf 'derived from the LineageOS Samsung vibrator HAL (hardware/samsung aidl/vibrator), Apache-2.0.\n'
    printf 'Frozen AIDL interface and libbase headers:\n'
    for project in "${HYOS_VIBRATOR_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/vibrator_build.sh (At30c) against the port vendor libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/vibrator_build.sh" "$root/scripts/dependencies.sh" \
        "$root/configs/vibrator/CMakeLists.txt"
    find "$module" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'Vibrator HAL built: %s\n' "$published"
