#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Exynos 9611 kernel (LineageOS 24.0, 4.14) with the HyOS990 series, before that platform
# joins the builder. By At30c. Runs on GitHub Actions (.github/workflows/kernel-9611.yml) or here.
#
# Usage: bash scripts/exynos9611_kernel.sh prepare|build [DEVICE] [--jobs N]
#   prepare   pinned sources in out/kernel/lineage-universal9611 with patches/kernel/lineage-universal9611
#   build     prepare, then Image and device trees in out/kernel/out-lineage/<DEVICE>
#   DEVICE    defconfig exynos9611-<DEVICE>_defconfig (default: f41, also the Galaxy M21s)
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
fail() { echo "Error: $*" >&2; exit 1; }
action=${1:-}; [[ $action == prepare || $action == build ]] || { sed -n 's/^# \{0,1\}//; 6,10p' "$0"; exit 2; }
shift
device=f41 jobs=$(nproc)
while (( $# )); do
    case $1 in
        --jobs) jobs=${2:?}; shift 2 ;;
        --*) fail "unknown option: $1" ;;
        *) device=$1; shift ;;
    esac
done
[[ $device =~ ^[a-z0-9]+$ ]] || fail "invalid device: $device"
patches="$root/patches/kernel/lineage-universal9611"
src="$HYOS_OUT_DIR/kernel/lineage-universal9611" build="$HYOS_OUT_DIR/kernel/build-lineage/$device"
out="$HYOS_OUT_DIR/kernel/out-lineage/$device"
(cd -- "$patches" && sha256sum --quiet -c SHA256SUMS) || fail 'patch series differs from its SHA256SUMS.'
series=$(sha256sum < "$patches/SHA256SUMS" | cut -c1-64)
state="$HYOS_EXYNOS9611_KERNEL_COMMIT $series"
if [[ $(cat -- "$src/.git/hyos-series" 2>/dev/null) != "$state" ]]; then
    echo "Preparing $src ($HYOS_EXYNOS9611_KERNEL_COMMIT)..."
    [[ -d $src/.git ]] || { mkdir -p -- "$src"; git -C "$src" init -q; git -C "$src" remote add origin "$HYOS_EXYNOS9611_KERNEL_URL"; }
    if ! git -C "$src" cat-file -e "$HYOS_EXYNOS9611_KERNEL_COMMIT^{commit}" 2>/dev/null; then
        for try in 1 2 3 4; do
            git -C "$src" -c http.version=HTTP/1.1 fetch -q --depth 1 origin "$HYOS_EXYNOS9611_KERNEL_COMMIT" && break
            (( try < 4 )) || fail 'kernel sources could not be fetched.'
            sleep 10
        done
    fi
    git -C "$src" checkout -q --force --detach "$HYOS_EXYNOS9611_KERNEL_COMMIT"
    git -C "$src" clean -fdq
    for p in "$patches"/*.patch; do
        git -C "$src" apply --whitespace=nowarn "$p" || fail "${p##*/} does not apply."
    done
    printf '%s\n' "$state" > "$src/.git/hyos-series"
fi
[[ $action == build ]] || exit 0

C="$HYOS_CLANG_DIR/bin"
[[ -x $C/clang ]] || fail "Android Clang missing: bash scripts/dependencies.sh install kernel"
[[ -f $src/arch/arm64/configs/exynos9611-${device}_defconfig ]] || fail "no defconfig for $device."
export CCACHE_DIR=${CCACHE_DIR:-"$HYOS_OUT_DIR/.cache/ccache-kernel"} PATH="$C:$PATH"
export KBUILD_BUILD_USER=hyos990 KBUILD_BUILD_HOST=hyos990
make_args=(-C "$src" O="$build" ARCH=arm64 LLVM=1 LLVM_IAS=1 CC="ccache $C/clang" LD="$C/ld.lld" AR="$C/llvm-ar"
    NM="$C/llvm-nm" OBJCOPY="$C/llvm-objcopy" OBJDUMP="$C/llvm-objdump" READELF="$C/llvm-readelf" STRIP="$C/llvm-strip"
    HOSTCC="$C/clang" HOSTCXX="$C/clang++" CROSS_COMPILE=aarch64-linux-gnu- LOCALVERSION=
    KSU_VERSION_OVERRIDE=30401 KSU_VERSION_TAG_OVERRIDE=v3.4.0-legacy)
mkdir -p -- "$build" "$out"
make "${make_args[@]}" "exynos9611-${device}_defconfig"
(cd -- "$build" && "$src/scripts/kconfig/merge_config.sh" -O "$build" -m .config "$src/arch/arm64/configs/hyos990.config")
make "${make_args[@]}" olddefconfig
for c in KSU KSU_MANUAL_HOOK KEXEC MI_HYPSYS_NETLINK NET_ACT_BPF XDP_SOCKETS; do
    grep -qx "CONFIG_$c=y" "$build/.config" || fail "CONFIG_$c was dropped."
done
make "${make_args[@]}" -k -j"$jobs" Image dtbs
install -m 0644 -- "$build/arch/arm64/boot/Image" "$out/Image"
install -m 0644 -- "$build/.config" "$out/config"
mkdir -p -- "$out/dtb"
find "$build/arch/arm64/boot/dts" \( -name 'exynos961*.dtb' -o -name "exynos9611-${device}_*.dtbo" \) -exec install -m 0644 -t "$out/dtb" -- {} +
# DTB and DTBO images with the tables of the LineageOS device tree (Parbindar7, configs/kernel).
tables="$root/configs/kernel/lineage-universal9611"
if [[ -f $tables/dtbo-$device.cfg ]]; then
    mkdtimg=$(command -v extreme-mkdtimg) || fail "extreme-mkdtimg missing: scripts/dependencies.sh install kernel"
    "$mkdtimg" cfg_create "$out/dtb.img" "$tables/dtb.cfg" -d "$out/dtb"
    "$mkdtimg" cfg_create "$out/dtbo.img" "$tables/dtbo-$device.cfg" -d "$out/dtb"
fi
printf 'source=%s\ncommit=%s\nseries=%s\ndevice=%s\ncompiler=%s\n' "$HYOS_EXYNOS9611_KERNEL_URL" \
    "$HYOS_EXYNOS9611_KERNEL_COMMIT" "$series" "$device" "$("$C/clang" --version | sed -n 1p)" > "$out/origin.txt"
(cd -- "$out" && find . -type f ! -name SHA256SUMS | LC_ALL=C sort | xargs sha256sum > SHA256SUMS)
echo "Kernel in $out"
