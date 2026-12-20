#!/usr/bin/env bash
# HyOS990: builds android.hardware.gatekeeper@1.0-service.teegris (ARM64), a HIDL 1.0 gatekeeper
# over the LineageOS TEEGRIS gatekeeper backend, for the OrangeFox recovery (TWRP 12.1 only talks
# to the HIDL gatekeeper; the LineageOS vendor ships the AIDL one). By At30c, GPL-3.0-or-later.
#
# Sources, fetched at pinned commits into out/tools/gatekeeper-lineage/src (licenses unchanged):
#   LineageOS hardware/samsung (Apache-2.0): aidl/gatekeeper/teegris/TeegrisGateKeeper.{cpp,h}
#     (the TEEGRIS "GATEKE" TA client, used unchanged) and teegris/teecl.h;
#   AOSP system/gatekeeper (Apache-2.0, tag android-17.0.0_r1): libgatekeeper headers;
#   LineageOS hardware/libhardware (Apache-2.0): hardware/hw_auth_token.h;
#   LineageOS hardware/interfaces (Apache-2.0): gatekeeper/1.0 .hal files.
# Our HIDL service: modules/exynos990/gatekeeper_hidl/Gatekeeper.cpp. The HIDL generator and the
# libhidl/libutils/libbase headers come from the audio build (scripts/audio_build.sh --stage host
# and its LineageOS 20.0 base). It links, like the audio HALs, with the NDK clang and the
# platform libc++ ABI (__1) against the real libraries: the LineageOS 24.0 y2s vendor
# (libhidlbase, libutils, libcutils, libbase, libc++, libgatekeeper, libteecl) and the Samsung
# stock system (android.hardware.gatekeeper@1.0.so, liblog.so), all present in the recovery.
#
# Usage: bash scripts/gatekeeper_build.sh [DEVICE] [--output DIR]   (DEVICE: default y2s; its
# LineageOS vendor, VENDOR_CODENAME of device.conf, provides the libraries to link against)
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
out_dir='' device=y2s
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --output) (( $# >= 2 )) || { echo 'Error: missing value for --output.' >&2; exit 2; }; out_dir=$2; shift 2 ;;
        --help|-h) sed -n '19,20p' "${BASH_SOURCE[0]}" | sed 's/^# //'; exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/gatekeeper}")
src="$HYOS_TOOLS_DIR/gatekeeper-lineage/src"
base="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"
module="$root/modules/exynos990/gatekeeper_hidl"
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
[[ -x $tc/bin/clang++ ]] || fail "NDK missing: $HYOS_AUDIO_NDK_DIR (bash scripts/dependencies.sh install audio)"
[[ -d $base/system/libhidl ]] || fail "audio base sources missing: $base (bash scripts/audio_sources.sh prepare)"
generator=''
for g in "$HYOS_OUT_DIR"/audio/*/host-clang/hidl-gen; do [[ -x $g ]] && { generator=$g; break; }; done
[[ -n $generator ]] || fail 'hidl-gen missing (bash scripts/audio_build.sh y2s --stage host).'
mkdir -p "$out_dir/logs" "$src"
exec 9> "$out_dir/.build.lock"
flock -n 9 || fail 'gatekeeper build in progress.'

# 1. Pinned sparse checkouts.
fetch() {
    local path=$1 url=$2 commit=$3; shift 3
    local dest="$src/$path"
    if [[ -d $dest/.git ]]; then
        [[ $(git -C "$dest" rev-parse HEAD) == "$commit" ]] || fail "$dest is not at $commit; remove it to fetch again."
        return 0
    fi
    rm -rf -- "$dest.tmp"
    git clone -q --filter=blob:none --no-checkout -- "$url" "$dest.tmp"
    git -C "$dest.tmp" sparse-checkout set --no-cone -- "$@"
    git -C "$dest.tmp" checkout -q "$commit"
    mv -- "$dest.tmp" "$dest"
}
printf 'Fetching sources...\n'
fetch hardware/samsung https://github.com/LineageOS/android_hardware_samsung \
    a00397212858960874f3bb96f22091c14182064e /aidl/gatekeeper/teegris/ /teegris/teecl.h
fetch system/gatekeeper https://android.googlesource.com/platform/system/gatekeeper \
    5b5e75b5bda9fccbc3132e9624cb25286babdaac /include/
fetch hardware/libhardware https://github.com/LineageOS/android_hardware_libhardware \
    d7f13275b6a210f56110b46609a2e83b2feccd99 /include/ /include_all/
fetch hardware/interfaces https://github.com/LineageOS/android_hardware_interfaces \
    a0221f11248a924532444fc7de85d41998b9fe1e /gatekeeper/1.0/

# 2. HIDL headers of android.hardware.gatekeeper@1.0 and of the android.hidl base and manager it uses.
printf 'Generating the HIDL headers...\n'
rm -rf -- "$out_dir/generated"
: > "$out_dir/logs/hidl-gen.log"
for package in android.hidl.base@1.0 android.hidl.manager@1.0 android.hardware.gatekeeper@1.0; do
    "$generator" -Lc++-headers -o "$out_dir/generated" \
        -r "android.hardware:$src/hardware/interfaces" \
        -r "android.hidl:$base/system/libhidl/transport" "$package" \
        >> "$out_dir/logs/hidl-gen.log" 2>&1 || { tail -20 "$out_dir/logs/hidl-gen.log" >&2; exit 1; }
done

# 3. Link inputs: the libraries the recovery provides.
# The HIDL interface library and liblog come from the HyperOS system (the Samsung SM-G986B system
# until 29/11/2026; the imported symbols and versions were checked identical).
hyos_load_device "$device" || exit 1
lineage=("$HYOS_OUT_DIR"/extract/lineage/"$HYOS_DEV_VENDOR_CODENAME"/*/fs/vendor/lib64)
donor=$(hyos_donor_dir) || exit 1
system=("$donor"/fs/system/system/lib64)
((  ${#lineage[@]} == 1 && ${#system[@]} == 1 )) || fail "need one LineageOS $HYOS_DEV_VENDOR_CODENAME vendor and one HyperOS system extraction."
link="$out_dir/link-input"
rm -rf -- "$link"; mkdir -p "$link"
for l in libhidlbase.so libutils.so libcutils.so libbase.so libc++.so libgatekeeper.so libteecl.so; do
    cp -L -- "${lineage[0]}/$l" "$link/" || fail "missing ${lineage[0]}/$l"
done
for l in android.hardware.gatekeeper@1.0.so liblog.so; do
    cp -L -- "${system[0]}/$l" "$link/" || fail "missing ${system[0]}/$l"
done

# 4. Build.
printf 'Building...\n'
artifact="$out_dir/bin/hw/android.hardware.gatekeeper@1.0-service.teegris"
mkdir -p "${artifact%/*}" "$out_dir/obj"
B=$base
includes=(-I "$module" -I "$src/hardware/samsung/aidl/gatekeeper/teegris" -I "$src/hardware/samsung/teegris"
    -I "$src/system/gatekeeper/include" -I "$src/hardware/libhardware/include" -I "$out_dir/generated"
    -I "$B/system/libhidl/base/include" -I "$B/system/libhidl/transport/include"
    -I "$B/system/libhwbinder/include" -I "$B/system/libbase/include" -I "$B/system/logging/liblog/include"
    -I "$B/system/core/libcutils/include" -I "$B/system/core/libutils/include"
    -I "$B/system/core/libsystem/include" -I "$B/system/libfmq/include" -I "$B/system/libfmq/base")
flags=(--target=aarch64-linux-android30 -fPIE -O2 -std=c++17 -Wall -D__ANDROID_VENDOR__ -DANDROID
    -D_LIBCPP_ABI_NAMESPACE=__1 -fno-rtti -fno-exceptions)
for f in "$src/hardware/samsung/aidl/gatekeeper/teegris/TeegrisGateKeeper.cpp" "$module/Gatekeeper.cpp"; do
    o="$out_dir/obj/$(basename "${f%.cpp}").o"
    "$tc/bin/clang++" "${flags[@]}" "${includes[@]}" -c "$f" -o "$o" \
        > "$out_dir/logs/${o##*/}.log" 2>&1 || { tail -30 "$out_dir/logs/${o##*/}.log" >&2; exit 1; }
done
"$tc/bin/clang++" --target=aarch64-linux-android30 -pie -nostdlib++ -Wl,--no-undefined \
    -Wl,--build-id=sha1 -Wl,--allow-shlib-undefined -o "$artifact" "$out_dir"/obj/*.o \
    "$link"/android.hardware.gatekeeper@1.0.so "$link"/libhidlbase.so "$link"/libutils.so \
    "$link"/libcutils.so "$link"/libbase.so "$link"/libgatekeeper.so "$link"/libteecl.so \
    "$link"/liblog.so "$link"/libc++.so > "$out_dir/logs/link.log" 2>&1 || { tail -30 "$out_dir/logs/link.log" >&2; exit 1; }
"$tc/bin/llvm-strip" --strip-unneeded "$artifact"

# 5. Checks, origin and notices.
"$tc/bin/llvm-readelf" -h "$artifact" | grep -q 'AArch64' || fail 'not an ARM64 ELF.'
needed=$("$tc/bin/llvm-readelf" -d "$artifact" | sed -n 's/.*Shared library: \[\(.*\)\]/\1/p' | sort | tr '\n' ' ')
{
    printf 'artifact=bin/hw/android.hardware.gatekeeper@1.0-service.teegris\n'
    printf 'needed=%s\n' "$needed"
    for p in hardware/samsung system/gatekeeper hardware/libhardware hardware/interfaces; do
        printf 'source=%s %s %s\n' "$p" "$(git -C "$src/$p" remote get-url origin)" "$(git -C "$src/$p" rev-parse HEAD)"
    done
    printf 'module=modules/exynos990/gatekeeper_hidl/Gatekeeper.cpp %s\n' "$(sha256sum < "$module/Gatekeeper.cpp" | cut -c1-64)"
    printf 'sha256=%s\n' "$(sha256sum < "$artifact" | cut -c1-64)"
} > "$out_dir/origin.txt"
printf 'Built %s\n' "$artifact"
cat -- "$out_dir/origin.txt"
