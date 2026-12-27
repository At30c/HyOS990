#!/usr/bin/env bash
# HyOS990: builds the HyOS990 face HAL (modules/exynos990/face/hal, docs/face-hal.md): an AIDL IFace V4 service
# that drives the Samsung face engine (libFaceService.so) in process, with the pinned NDK and the build-tools 37
# AIDL generator, against the vendor of the port (which must already carry the Samsung face files: run the
# patches stage with FACE_UNLOCK=samsung first). By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=f41 jobs=4 port='' out_dir='' extra=''
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port-dir|--output|--jobs|--extra-libs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; --extra-libs) extra=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/face_hal_build.sh [DEVICE] [--jobs N] [--port-dir DIR] [--output DIR] [--extra-libs DIR]'
            echo '--extra-libs: vendor libraries not in the port yet (the face module output), searched before the port.'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies face-hal build
if [[ -z $port ]]; then
    port="$HYOS_OUT_DIR/port/$device-lineage"
    [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device"
fi
port=$(readlink -m -- "$port")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/face-hal/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
module="$root/modules/exynos990/face/hal"
sources="$HYOS_TOOLS_DIR/face-hyos/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_FACEHAL_API"
artifact=bin/hw/android.hardware.biometrics.face-service.hyos
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: face HAL build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Pinned partial checkouts (same method as scripts/fingerprint_hal_build.sh).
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
for project in "${HYOS_FACEHAL_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
hw="$sources/hardware/interfaces"
fn="$sources/frameworks/native"
[[ -f $hw/biometrics/face/1.0/IBiometricsFaceClientCallback.hal && -f $fn/aidl/gui/android/view/Surface.aidl &&
   -f $fn/libs/nativewindow/include/android/native_window_aidl.h && -f $module/Session.cpp ]] ||
    { echo 'Error: face HAL sources incomplete.' >&2; exit 1; }
for header in "$base/system/libhidl/libhidlmemory/include/hidlmemory/mapping.h" \
              "$base/hardware/libhardware/include/hardware/hw_auth_token.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done

# 2. NDK code of the frozen AIDL interfaces: face compiled in, the others headers only (vendor libraries linked).
rm -rf -- "$out_dir/generated"; mkdir -p "$out_dir/generated/"{include,src,hidl}
imports=(-I "$fn/aidl/gui")
for entry in "${HYOS_FACEHAL_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    imports+=(-I "$hw/$dir")
done
for entry in "${HYOS_FACEHAL_AIDL[@]}"; do
    IFS='|' read -r package dir version hash <<< "$entry"
    [[ $(tail -n 1 "$hw/$dir/.hash") == "$hash" ]] || { echo "Error: frozen AIDL hash of $package differs." >&2; exit 1; }
    mapfile -d '' -t files < <(find "$hw/$dir/${package//.//}" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
    step "generate-$package" android-aidl37 --lang=ndk --structured --stability=vintf \
        --version="$version" --hash="$hash" --min_sdk_version="$HYOS_FACEHAL_API" "${imports[@]}" \
        -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
done

# 3. HIDL headers: the face@1.0 callback base, the reconstructed Samsung callback, hidl base and memory.
generator=''
for g in "$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen" "$HYOS_OUT_DIR"/audio/*/host-clang/hidl-gen; do
    [[ -x $g ]] && { generator=$g; break; }
done
if [[ -z $generator ]]; then
    step hidl-gen-host bash "$root/scripts/audio_build.sh" "$device" --stage host --jobs "$jobs"
    generator="$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen"
fi
[[ -x $generator ]] || { echo 'Error: hidl-gen missing.' >&2; exit 1; }
for package in android.hidl.base@1.0 android.hidl.manager@1.0 android.hidl.memory@1.0 \
    android.hardware.biometrics.face@1.0 vendor.samsung.hardware.biometrics.face@2.0; do
    step "hidl-${package//@/_}" "$generator" -Lc++-headers -o "$out_dir/generated/hidl" \
        -r "android.hardware:$hw" -r "android.hidl:$base/system/libhidl/transport" \
        -r "vendor.samsung.hardware:$module/hidl/vendor/samsung/hardware" "$package"
done

# 4. Link inputs from the port (LineageOS vendor with the Samsung face files, Android 17 system).
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
vendorlib="$port/fs/vendor/lib64"
[[ -z $extra ]] || extra=$(readlink -m -- "$extra")
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=()
for lib in libbase libc++ libutils libcutils libhidlbase libhidlmemory android.hidl.memory@1.0 \
    android.hardware.biometrics.common-V4-ndk android.hardware.keymaster-V4-ndk android.hardware.common-V2-ndk \
    android.hardware.biometrics.face@1.0 vendor.samsung.hardware.biometrics.face@2.0 libFaceService; do
    if [[ -n $extra && -f $extra/$lib.so ]]; then inputs+=("$extra/$lib.so"); else inputs+=("$vendorlib/$lib.so"); fi
done
inputs+=("$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so" "$system/lib64/libnativewindow.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input (the Samsung face files: --extra-libs or the port)" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 5. Build: android-15 libbase headers first (the Android 17 vendor libbase has the newer API).
includes="$sources/system/libbase/include;$fn/libs/nativewindow/include;$fn/libs/arect/include;$fn/libs/nativebase/include"
includes+=";$base/system/libhidl/base/include;$base/system/libhidl/transport/include;$base/system/libhidl/libhidlmemory/include"
includes+=";$base/system/libfmq/base;$base/system/libhwbinder/include;$base/system/core/libutils/include"
includes+=";$base/system/core/libcutils/include"
includes+=";$base/system/core/libsystem/include;$base/system/logging/liblog/include;$base/hardware/libhardware/include"
# The binder NDK headers of the same frameworks/native as the AIDL generator (asBinderReference and the other
# helpers the build-tools 37 code uses), not the Android 13 ones of the audio tree.
includes+=";$fn/libs/binder/ndk/include_cpp;$fn/libs/binder/ndk/include_platform;$fn/libs/binder/ndk/include_ndk"
step configure cmake -S "$root/configs/face-hal" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_FACEHAL_API-clang++" \
    -DFACE_SOURCE_DIR="$module" -DFACE_GENERATED_DIR="$out_dir/generated" \
    -DFACE_LINK_DIR="$link" "-DFACE_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/${artifact##*/}"
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the HAL is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the HAL.' >&2; exit 1;
}

# 6. Static audit: every undefined symbol must be exported by the vendor/system libraries it links.
needed=()
while IFS= read -r name; do
    found=''
    for dir in ${extra:+"$extra"} "$vendorlib" "$system/lib64"; do
        [[ -f $dir/$name ]] || continue
        found="$dir/$name"; break
    done
    case $name in libc.so|libm.so|libdl.so) [[ -n $found ]] || continue ;; esac
    [[ -n $found ]] || { echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1; }
    needed+=("$found")
done < <(printf '%s\n' "$dynamic" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
# Bionic (libc, libm, libdl) is not in the port tree: its NDK stubs of the build API stand in.
for lib in libc libm libdl; do
    needed+=("$tc/sysroot/usr/lib/aarch64-linux-android/$HYOS_FACEHAL_API/$lib.so")
done
"$tc/bin/llvm-readelf" --dyn-syms --wide "${needed[@]}" | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$binary" | \
    awk '$7 == "UND" && $5 == "GLOBAL" && $8 != "" { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" \
    > "$out_dir/logs/symbols-missing.txt" || true
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the vendor/system libraries:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 7. Publication.
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/bin/hw" "$published/vendor/etc/init" "$published/vendor/etc/vintf/manifest"
cp -- "$binary" "$published/vendor/$artifact"
cp -- "$module/android.hardware.biometrics.face-service.hyos.rc" "$published/vendor/etc/init/"
cp -- "$module/android.hardware.biometrics.face-service.hyos.xml" "$published/vendor/etc/vintf/manifest/"
{
    printf 'android.hardware.biometrics.face-service.hyos: HyOS990 face HAL (modules/exynos990/face/hal),\n'
    printf 'AIDL IFace V4 over the Samsung face engine libFaceService.so of the vendor. GPL-3.0-or-later (At30c).\n'
    printf 'Frozen AIDL interfaces, the face@1.0 HIDL definition, libbase and nativewindow headers (Apache-2.0):\n'
    for project in "${HYOS_FACEHAL_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/face_hal_build.sh against the port vendor libraries.\n'
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/face_hal_build.sh" "$root/scripts/dependencies.sh" "$root/configs/face-hal/CMakeLists.txt"
    find "$module" -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'Face HAL built: %s\n' "$published"
