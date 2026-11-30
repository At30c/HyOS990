#!/usr/bin/env bash
# HyOS990: builds the AOSP default boot control HAL (android.hardware.boot-service.default, AIDL
# android.hardware.boot V1) for virtual A/B, with the pinned NDK/AIDL against the VNDK of the port
# vendor. By At30c, GPL-3.0-or-later. The sources (The Android Open Source Project, through
# LineageOS) keep Apache-2.0 and are fetched at pinned commits.
# The HAL keeps the AOSP bootloader_control at offset 2048 of misc, the structure the kernel
# (ExtremeKRNL patch 0017) reads at boot to pick the slot.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
device=y2s jobs=4 port='' out_dir=''
while (( $# )); do
    case $1 in
        y2s|y2slte) device=$1; shift ;;
        --port-dir|--output|--jobs)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in --port-dir) port=$2 ;; --output) out_dir=$2 ;; --jobs) jobs=$2 ;; esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/bootctl_build.sh [y2s|y2slte] [--jobs N] [--port-dir DIR] [--output DIR]'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ $jobs =~ ^[1-9][0-9]*$ ]] || exit 2
hyos_check_dependencies bootctl build
port=$(readlink -m -- "${port:-$HYOS_OUT_DIR/port/$device}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/bootctl/$device}")
[[ $out_dir != / && $out_dir != "$root" && $out_dir != "$port" && $out_dir != "$port/"* ]] || exit 2
sources="$HYOS_TOOLS_DIR/bootctl-aosp/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
objects="$out_dir/arm64-api$HYOS_BOOTCTL_API"
artifact=bin/hw/android.hardware.boot-service.default
mkdir -p "$out_dir/logs" "$sources"
exec 9> "$out_dir/.build.lock"
flock -n 9 || { echo 'Error: boot control build in progress.' >&2; exit 1; }
step() {
    local name=$1; shift
    printf '%s...\n' "$name"
    if ! "$@" > "$out_dir/logs/$name.log" 2>&1; then tail -n 40 "$out_dir/logs/$name.log" >&2; return 1; fi
}

# 1. Pinned partial checkouts.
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
for project in "${HYOS_BOOTCTL_SOURCE_PROJECTS[@]}"; do
    IFS='|' read -r path url commit dirs <<< "$project"
    read -ra dirs <<< "$dirs"
    step "fetch-${path//\//_}" fetch "$path" "$url" "$commit" "${dirs[@]}"
done
exec 8>&-
hal="$sources/hardware/interfaces/boot"
api="$hal/aidl/aidl_api/android.hardware.boot/$HYOS_BOOTCTL_AIDL_VERSION"
[[ -f $hal/aidl/default/BootControl.cpp && -f $sources/system/core/fs_mgr/libfstab/fstab.cpp &&
   -f $api/android/hardware/boot/IBootControl.aidl ]] || { echo 'Error: boot control sources incomplete.' >&2; exit 1; }
[[ $(tail -n 1 "$api/.hash") == "$HYOS_BOOTCTL_AIDL_HASH" ]] || {
    echo 'Error: frozen AIDL hash differs from the catalog.' >&2; exit 1;
}
for header in "$base/system/libbase/include/android-base/logging.h" \
              "$base/system/libhidl/base/include/hidl/HidlSupport.h" \
              "$base/frameworks/native/libs/binder/ndk/include_cpp/android/binder_interface_utils.h"; do
    [[ -f $header ]] || { echo "Error: prepare the audio sources first (missing $header)." >&2; exit 1; }
done
# Working copy with the HyOS990 patches; the checkouts stay clean.
work="$out_dir/src"
rm -rf -- "$work"; mkdir -p "$work"
(cd "$sources" && find . -path '*/.git' -prune -o -type f -not -name '.sources.lock' -print0 | \
    cpio -0 -pdm --quiet "$work")
for patch_file in "$root"/patches/bootctl/*.patch; do
    step "patch-${patch_file##*/}" patch -d "$work" -p1 --no-backup-if-mismatch -i "$patch_file"
done

# 2. NDK code of the frozen AIDL interface and HIDL boot@1.1 headers (libboot_control.h).
mapfile -d '' -t files < <(find "$api" -name '*.aidl' -type f -print0 | LC_ALL=C sort -z)
rm -rf -- "$out_dir/generated"; mkdir -p "$out_dir/generated/"{include,src}
step generate-aidl android-aidl --lang=ndk --structured --stability=vintf \
    --version="$HYOS_BOOTCTL_AIDL_VERSION" --hash="$HYOS_BOOTCTL_AIDL_HASH" \
    --min_sdk_version="$HYOS_BOOTCTL_API" -I "$api" \
    -h "$out_dir/generated/include" -o "$out_dir/generated/src" "${files[@]}"
generator="$HYOS_OUT_DIR/audio/$device/host-clang/hidl-gen"
[[ -x $generator ]] || step hidl-gen-host bash "$root/scripts/audio_build.sh" "$device" --stage host --jobs "$jobs"
[[ -x $generator ]] || { echo "Error: hidl-gen missing: $generator" >&2; exit 1; }
for package in android.hidl.base@1.0 android.hidl.manager@1.0 android.hardware.boot@1.0 android.hardware.boot@1.1; do
    step "hidl-${package//@/_}" "$generator" -Lc++-headers -o "$out_dir/generated/include" \
        -r "android.hardware:$sources/hardware/interfaces" \
        -r "android.hidl:$base/system/libhidl/transport" "$package"
done

# 3. Link inputs: VNDK libbase/libc++ from the port APEX, LLNDK from the system.
vndk=''
for prop in "$port/fs/vendor/build.prop" "$port/fs/vendor/default.prop" "$port/fs/vendor/etc/build.prop"; do
    [[ -f $prop ]] || continue
    value=$(sed -n 's/^ro\.vndk\.version=//p' "$prop" | tail -n 1)
    [[ -z $value ]] || vndk=$value
done
[[ -z $vndk || $vndk =~ ^[0-9]+$ ]] || { echo 'Error: invalid ro.vndk.version in the port vendor.' >&2; exit 1; }
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
apex_runtime() (
    apex=$1
    [[ -f $apex ]] || { echo "Error: APEX missing: $apex" >&2; exit 1; }
    hash=$(sha256sum < "$apex"); hash=${hash%% *}
    dest="$out_dir/runtime/$hash"
    if [[ ! -f $dest/ready ]]; then
        rm -rf -- "$dest"; mkdir -p "$dest/fs"
        unzip -p "$apex" apex_payload.img > "$dest/payload.img"
        if [[ $(od -An -tx4 -j1024 -N4 "$dest/payload.img") == *e0f5e1e2* ]]; then
            fsck.erofs --extract="$dest/fs" --no-preserve "$dest/payload.img" > "$out_dir/logs/apex-$hash.log" 2>&1
        else
            debugfs -R "rdump /lib64 \"$dest/fs\"" "$dest/payload.img" > "$out_dir/logs/apex-$hash.log" 2>&1
        fi
        [[ -d $dest/fs/lib64 ]] || { echo "Error: ARM64 libraries not extracted from $apex." >&2; exit 1; }
        rm -- "$dest/payload.img"
        printf '%s\n' "$hash" > "$dest/ready"
    fi
    printf '%s\n' "$dest/fs/lib64"
)
if [[ -n $vndk ]]; then
    vndklib=$(apex_runtime "$port/fs/system_ext/apex/com.android.vndk.v$vndk.apex")
else
    # Android 17 vendor without VNDK (LineageOS 24.0 base): the vendor carries its own libbase and
    # libc++ (vendor variants), which the HAL links to and loads.
    vndklib="$port/fs/vendor/lib64"
    [[ -f $vndklib/libbase.so && -f $vndklib/libc++.so ]] || { echo 'Error: no VNDK and no vendor libbase/libc++.' >&2; exit 1; }
    vndk=none
fi
bionic=$(apex_runtime "$system/apex/com.android.runtime.apex")/bionic
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
inputs=("$vndklib/libbase.so" "$vndklib/libc++.so" "$system/lib64/libbinder_ndk.so" "$system/lib64/liblog.so")
for input in "${inputs[@]}"; do
    [[ -f $input ]] || { echo "Error: link input missing: $input" >&2; exit 1; }
    cp -p -- "$input" "$link/"
done
sha256sum "${inputs[@]}" > "$out_dir/logs/link-inputs.sha256"

# 4. Build.
includes="$base/system/libbase/include;$base/system/libhidl/base/include;$base/system/libhidl/transport/include"
includes+=";$base/system/core/libutils/include;$base/system/core/libcutils/include"
includes+=";$base/system/logging/liblog/include;$base/system/core/libsystem/include;$base/system/libfmq/include;$base/system/libfmq/base"
includes+=";$base/frameworks/native/libs/binder/ndk/include_cpp;$base/frameworks/native/libs/binder/ndk/include_platform"
# Without VNDK the HAL links to the vendor libbase of Android 17, whose API is the newer one
# (Basename(string_view), templated Trim): compile against the android-15 libbase headers first.
[[ $vndk != none ]] || includes="$work/system/libbase/include;$includes"
step configure cmake -S "$root/configs/bootctl" -B "$objects" -G Ninja \
    -DCMAKE_SYSTEM_NAME=Linux -DCMAKE_SYSTEM_PROCESSOR=aarch64 \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_CXX_COMPILER="$tc/bin/aarch64-linux-android$HYOS_BOOTCTL_API-clang++" \
    -DBOOTCTL_SOURCE_DIR="$work" -DBOOTCTL_GENERATED_DIR="$out_dir/generated" \
    -DBOOTCTL_LINK_DIR="$link" "-DBOOTCTL_INCLUDE_DIRS=$includes"
step build cmake --build "$objects" -j "$jobs"
binary="$objects/${artifact##*/}"
header=$("$tc/bin/llvm-readelf" -h "$binary")
[[ $header == *ELF64* && $header == *AArch64* ]] || { echo 'Error: the HAL is not ARM64.' >&2; exit 1; }
dynamic=$("$tc/bin/llvm-readelf" -d "$binary")
[[ $dynamic != *RUNPATH* && $dynamic != *RPATH* && $dynamic != *libc++_shared.so* ]] || {
    echo 'Error: NDK shared runtime or search path in the HAL.' >&2; exit 1;
}

# 5. Static audit: every DT_NEEDED in the vendor/VNDK/system/Bionic of the port and every
# undefined symbol (global or weak) exported by them. Namespaces still need the device.
needed=()
while IFS= read -r name; do
    found=''
    for dir in "$port/fs/vendor/lib64" "$vndklib" "$system/lib64" "$bionic"; do
        [[ -f $dir/$name ]] || continue
        found="$dir/$name"; break
    done
    [[ -n $found ]] || { echo "Error: unresolved DT_NEEDED: $name" >&2; exit 1; }
    needed+=("$found")
done < <(printf '%s\n' "$dynamic" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
"$tc/bin/llvm-readelf" --dyn-syms --wide "${needed[@]}" | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-available.txt"
"$tc/bin/llvm-readelf" --dyn-syms --wide "$binary" | \
    awk '$7 == "UND" && ($5 == "GLOBAL" || $5 == "WEAK") && $8 != "" { sub(/@.*/, "", $8); print $8 }' | \
    LC_ALL=C sort -u > "$out_dir/logs/symbols-required.txt"
LC_ALL=C comm -23 "$out_dir/logs/symbols-required.txt" "$out_dir/logs/symbols-available.txt" \
    > "$out_dir/logs/symbols-missing.txt"
if [[ -s $out_dir/logs/symbols-missing.txt ]]; then
    echo 'Error: symbols not found in the selected runtimes:' >&2
    cat "$out_dir/logs/symbols-missing.txt" >&2; exit 1
fi

# 6. Publication: binary, RC at the vendor path (the upstream one points into an APEX) and the
# upstream VINTF fragment.
published=$(mktemp -d "$out_dir/result.XXXXXX")
mkdir -p "$published/vendor/bin/hw" "$published/vendor/etc/init" "$published/vendor/etc/vintf/manifest"
cp -- "$binary" "$published/vendor/$artifact"
cat > "$published/vendor/etc/init/android.hardware.boot-service.default.rc" <<'EOF'
# HyOS990: AOSP default boot control HAL (upstream RC points into com.android.hardware.boot).
service vendor.boot-default /vendor/bin/hw/android.hardware.boot-service.default
    class early_hal
    user root
    group root
EOF
cp -- "$hal/aidl/default/android.hardware.boot-service.default.xml" "$published/vendor/etc/vintf/manifest/"
{
    printf 'android.hardware.boot-service.default: AOSP hardware/interfaces boot/aidl/default and\n'
    printf 'boot/1.1/default/boot_control, bootable/recovery bootloader_message, system/core\n'
    printf 'fs_mgr/libfstab (through LineageOS), Apache-2.0:\n'
    for project in "${HYOS_BOOTCTL_SOURCE_PROJECTS[@]}"; do printf '  %s\n' "$project"; done
    printf 'Built by scripts/bootctl_build.sh (At30c) against VNDK %s.\n' "$vndk"
} > "$published/ORIGIN.txt"
cp -- "$HYOS_AUDIO_NDK_DIR/NOTICE" "$HYOS_AUDIO_NDK_DIR/NOTICE.toolchain" "$published/"
{
    sha256sum "$root/scripts/bootctl_build.sh" "$root/scripts/dependencies.sh" \
        "$root/configs/bootctl/CMakeLists.txt" "$root"/patches/bootctl/*.patch
    find "$sources" -type f -not -path '*/.git/*' -not -name '.sources.lock' -print0 | \
        LC_ALL=C sort -z | xargs -0 sha256sum
} > "$published/BUILD-INPUTS.sha256"
cp -- "$out_dir/logs/link-inputs.sha256" "$published/LINK-INPUTS.sha256"
(cd "$published" && find vendor -type f -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > SHA256SUMS)
previous=$(readlink -- "$out_dir/current" 2>/dev/null || true)
ln -sfn -- "${published##*/}" "$out_dir/current"
[[ -z $previous || $previous == "${published##*/}" ]] || rm -rf -- "${out_dir:?}/$previous"
printf 'Boot control HAL built: %s\n' "$published"
