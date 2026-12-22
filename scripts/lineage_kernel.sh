#!/usr/bin/env bash
# HyOS990: builds the LineageOS 24.0 kernel (android_kernel_samsung_universal9830, pinned in the
# catalog) for the LineageOS vendor base (docs/lineage-base.md): Image, dtb.img and dtbo.img.
# By At30c, GPL-3.0-or-later. The kernel keeps GPL-2.0; our patches go in patches/kernel/lineage/.
#
# Usage: bash scripts/lineage_kernel.sh [DEVICE] [--jobs N] [--loader]
# Output: out/kernel/out-lineage/<device>/{Image,dtb.img,dtbo.img,origin.txt,SHA256SUMS}, and
# dtbo-<other>.img for each SHARED_DEVICES entry (one ROM for several models; the model option of the
# device fragment only selects the overlays, no C code reads it).
# --loader: the ShitBootloader loader kernel (configs/kernel/lineage/loader.config, no secure world),
# own objects and output in <device>-loader (Image, origin.txt, SHA256SUMS).
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
device=y2s jobs=$(nproc) loader=0
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --jobs) jobs=${2:?}; shift 2 ;;
        --loader) loader=1; shift ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
fail() { echo "Error: $*" >&2; exit 1; }
hyos_check_dependencies kernel build
# Kernel source, defconfig, fragments, series and tables from the platform and the device
# (platforms/<platform>/platform.conf, devices/<device>/device.conf).
hyos_load_device "$device" || exit 1
kernel_url=$(hyos_catalog KERNEL_URL) kernel_commit=$(hyos_catalog KERNEL_COMMIT)
series_dir="$root/$HYOS_PLAT_KERNEL_PATCHES"
src="$HYOS_OUT_DIR/kernel/$HYOS_PLAT_KERNEL_TREE"
variant=$device
(( loader )) && variant=$device-loader
build="$HYOS_OUT_DIR/kernel/build-lineage/$variant"
out="$HYOS_OUT_DIR/kernel/out-lineage/$variant"
mkdir -p "$build" "$out"
exec 9> "$HYOS_OUT_DIR/kernel/.lineage-kernel.lock"
flock 9

# 1. Pinned source, then our own series (patches/kernel/lineage, applied once, recorded in .hyos-series).
if [[ ! -d $src/.git ]]; then
    git init -q "$src"
    git -C "$src" remote add origin "$kernel_url"
    git -C "$src" fetch -q --depth=1 origin "$kernel_commit"
    git -C "$src" checkout -q --detach FETCH_HEAD
fi
# The pinned commit is part of the series key: a new pin (base update, 22/12/2026) reapplies the
# series below, after moving the checkout to it.
series=$( { printf '%s\n' "$kernel_commit"; cat "$series_dir"/*.patch 2>/dev/null || true; } | sha256sum | cut -c1-64)
# Device kernel patches (device.conf KERNEL_DEVICE_PATCHES, optional): the devices of a platform
# share the checkout above, so a device with its own patches gets its own git worktree of it
# (out/kernel/<KERNEL_TREE>-<device>, same pinned commit) with the platform series and then its own.
# A device without them keeps building from the shared tree, unchanged.
device_series_dir=''
if [[ -n ${HYOS_DEV_KERNEL_DEVICE_PATCHES:-} ]]; then
    device_series_dir="$root/$HYOS_DEV_KERNEL_DEVICE_PATCHES"
    tree="$src-$device"
    if [[ ! -e $tree ]]; then
        git -C "$src" worktree prune
        git -C "$src" worktree add -q --detach "$tree" "$kernel_commit"
    fi
    [[ -f $tree/.git ]] || fail "$tree is not a worktree of $src."
    src=$tree
    series=$( { printf '%s\n' "$series"; for p in "$device_series_dir"/*.patch; do
        [[ -f $p ]] && { printf '%s\n' "${p##*/}"; cat -- "$p"; }; done; } | sha256sum | cut -c1-64)
fi
if [[ $(cat "$src/.hyos-series" 2>/dev/null) != "$series" ]]; then
    # Reapplying the whole series gives every patched file a new mtime, and include/linux/seccomp.h
    # (KernelSU) alone makes make rebuild ~3000 objects. The SHA-256 and mtime of each file the
    # series touched are kept before the reset; after the series, a file whose content is the same
    # gets its old mtime back, so only the files that really changed are rebuilt.
    stamps=$(mktemp)
    trap 'rm -f -- "$stamps"' EXIT
    {
        git -C "$src" diff -z --name-only HEAD
        git -C "$src" ls-files -z --others --exclude-standard
    } | while IFS= read -r -d '' path; do
        [[ $path == .hyos-series || ! -f $src/$path || -L $src/$path ]] && continue
        printf '%s %s %s\0' "$(sha256sum < "$src/$path" | cut -c1-64)" "$(stat -c %.9Y -- "$src/$path")" "$path"
    done > "$stamps"
    git -C "$src" checkout -q -- . && git -C "$src" clean -q -fd -e .hyos-series
    if [[ $(git -C "$src" rev-parse HEAD) != "$kernel_commit" ]]; then
        git -C "$src" cat-file -e "$kernel_commit^{commit}" 2>/dev/null ||
            git -C "$src" fetch -q --depth=1 origin "$kernel_commit"
        git -C "$src" checkout -q --detach "$kernel_commit" || fail "cannot check out the pinned commit $kernel_commit."
        echo "Kernel source moved to the pinned commit ${kernel_commit:0:12}."
    fi
    for patch_file in "$series_dir"/*.patch ${device_series_dir:+"$device_series_dir"/*.patch}; do
        [[ -f $patch_file ]] || continue
        git -C "$src" apply --whitespace=nowarn "$patch_file" || fail "patch failed: ${patch_file#"$root/"}"
    done
    kept=0 changed=0
    while IFS= read -r -d '' entry; do
        hash=${entry%% *} rest=${entry#* }
        mtime=${rest%% *} path=${rest#* }
        if [[ -f $src/$path && $(sha256sum < "$src/$path" | cut -c1-64) == "$hash" ]]; then
            touch -m -d "@$mtime" -- "$src/$path" && kept=$((kept + 1))
        else
            changed=$((changed + 1))
        fi
    done < "$stamps"
    echo "Series reapplied: $kept files with the same content kept their mtime, $changed changed."
    printf '%s\n' "$series" > "$src/.hyos-series"
fi
[[ $(git -C "$src" rev-parse HEAD) == "$kernel_commit" ]] || fail "$src is not at the pinned commit."

# 2. Build: exynos9830_defconfig + <device>.config + hyos990.config (our fragment, patch 0010),
# the project Android Clang (LLVM=1), the
# Samsung build variables of build_kernel.sh.
C="$HYOS_CLANG_DIR/bin"
export PATH="$C:$PATH" PLATFORM_VERSION=11 ANDROID_MAJOR_VERSION=r SEC_BUILD_CONF_VENDOR_BUILD_OS=13
# ccache (01/12/2026, user request: faster rebuilds between kexec tests): keyed on the compiler and
# flags; paths under the source tree are made relative so the cache survives a new checkout.
export CCACHE_DIR="$HYOS_OUT_DIR/.cache/ccache-kernel" CCACHE_BASEDIR="$src" CCACHE_NOHASHDIR=1 CCACHE_MAXSIZE=8G
make_args=(-C "$src" O="$build" ARCH=arm64 LLVM=1 LLVM_IAS=1 CC="ccache $C/clang" LD="$C/ld.lld"
    AR="$C/llvm-ar" NM="$C/llvm-nm" OBJCOPY="$C/llvm-objcopy" OBJDUMP="$C/llvm-objdump"
    STRIP="$C/llvm-strip" HOSTCC="$C/clang" HOSTCXX="$C/clang++"
    CROSS_COMPILE=aarch64-linux-gnu- CLANG_TRIPLE=aarch64-linux-gnu-)
# KernelSU-Next comes from patch 0004 as plain files (no .git), so its Kbuild fell back to version 1
# and tag v0.0.1, which the Manager showed as "v0.0.1 (1-6)". Pin the values it reports for the
# imported legacy commit e5f5ec998de8: code 30401 (30000 + commit count + 289, as the ExtremeKRNL
# build of the same commit reported) and the closest upstream tag, v3.4.0-legacy (01/12/2026).
make_args+=(KSU_VERSION_OVERRIDE=30401 KSU_VERSION_TAG_OVERRIDE=v3.4.0-legacy)
# Skip an unchanged build (18/12/2026, owner's request: kernel_slot.sh rebuilt the loader kernel on
# every call). The key covers what the build reads from outside the patched tree: the pinned commit,
# the platform and device series (both already in $series), the variant, the defconfig and fragment
# names, the loader fragment, the DTB/DTBO tables, the compiler, the make arguments and this script.
# The defconfig and fragments themselves live in the tree, which only changes through the series.
# A local edit inside the checkout is not seen: delete out-lineage/<variant>/inputs.sha256 to force.
inputs=$( {
    printf '%s\n' "$kernel_commit" "$series" "$variant" "$HYOS_PLAT_KERNEL_DEFCONFIG" \
        "$HYOS_DEV_KERNEL_DEVICE_FRAGMENT" "${HYOS_PLAT_KERNEL_FRAGMENT:-}" "${make_args[*]}"
    "$C/clang" --version | sed -n 1p
    if (( loader )); then
        cat -- "$root/${HYOS_PLAT_KERNEL_LOADER_CONFIG:?the platform has no KERNEL_LOADER_CONFIG}"
    else
        cat -- "$root/$HYOS_PLAT_KERNEL_DTB_TABLE" "$root/$HYOS_DEV_KERNEL_DTBO_TABLE"
        while IFS='|' read -r other _ _ _ fragment table; do
            [[ $other == "$device" ]] || { printf '%s %s\n' "$other" "$fragment"; cat -- "$root/$table"; }
        done <<< "$HYOS_DEV_SHARED_TABLE"
    fi
    cat -- "${BASH_SOURCE[0]}"
} | sha256sum | cut -c1-64)
outputs=(Image origin.txt)
shared=()
while IFS='|' read -r other _; do [[ $other == "$device" ]] || shared+=("$other"); done <<< "$HYOS_DEV_SHARED_TABLE"
if (( ! loader )); then
    outputs+=(dtb.img dtbo.img)
    for other in "${shared[@]}"; do outputs+=("dtbo-$other.img"); done
fi
unchanged=1
for f in "${outputs[@]}"; do [[ -s $out/$f ]] || unchanged=0; done
if (( unchanged )) && [[ $(cat "$out/inputs.sha256" 2>/dev/null) == "$inputs" ]] &&
    (cd "$out" && sha256sum --quiet -c SHA256SUMS 2>/dev/null); then
    printf 'Kernel unchanged (%s), build skipped: %s\n' "$variant" "$out"
    exit 0
fi
rm -f -- "$out/inputs.sha256"
make "${make_args[@]}" "$HYOS_PLAT_KERNEL_DEFCONFIG" "$HYOS_DEV_KERNEL_DEVICE_FRAGMENT" ${HYOS_PLAT_KERNEL_FRAGMENT:-}
if (( loader )); then
    # The loader fragment goes on top; olddefconfig drops whatever depended on the removed parts.
    KCONFIG_CONFIG="$build/.config" "$src/scripts/kconfig/merge_config.sh" -m -O "$build" "$build/.config" \
        "$root/${HYOS_PLAT_KERNEL_LOADER_CONFIG:?the platform has no KERNEL_LOADER_CONFIG}" > /dev/null
    make "${make_args[@]}" olddefconfig
    grep -q "^CONFIG_TZDEV=y" "$build/.config" && fail "loader config still has CONFIG_TZDEV."
    make "${make_args[@]}" -j"$jobs" Image
    cp -- "$build/arch/arm64/boot/Image" "$out/Image"
    {
        printf "source=%s\ncommit=%s\nseries=%s\ndevice=%s\nvariant=loader\n" "$kernel_url" \
            "$kernel_commit" "$series" "$device"
        [[ -z $device_series_dir ]] || printf "device_patches=%s\n" "$HYOS_DEV_KERNEL_DEVICE_PATCHES"
        strings -n 8 "$out/Image" | awk "/Linux version/ && !found { print; found = 1 }"
    } > "$out/origin.txt"
    (cd "$out" && sha256sum Image > SHA256SUMS)
    printf '%s\n' "$inputs" > "$out/inputs.sha256"
    printf "Loader kernel built: %s\n" "$out"
    exit 0
fi
make "${make_args[@]}" -j"$jobs"

# 3. DTB and DTBO images with the LineageOS tables (configs/kernel/lineage/).
mkdtimg=$(command -v extreme-mkdtimg)
"$mkdtimg" cfg_create "$out/dtb.img" "$root/$HYOS_PLAT_KERNEL_DTB_TABLE" \
    -d "$build/$HYOS_PLAT_KERNEL_DTB_DIR"
"$mkdtimg" cfg_create "$out/dtbo.img" "$root/$HYOS_DEV_KERNEL_DTBO_TABLE" \
    -d "$build/$HYOS_PLAT_KERNEL_DTBO_DIR"
# Overlays of the other devices of this ROM: same tree and configuration, only the model changes.
# Own objects, so this device's configuration (and its incremental build) stays untouched.
dtbos=(dtbo.img)
while IFS='|' read -r other _ _ _ fragment table; do
    [[ $other != "$device" ]] || continue
    other_args=("${make_args[@]/#O=*/O=$build-dtbo-$other}")
    make "${other_args[@]}" "$HYOS_PLAT_KERNEL_DEFCONFIG" "$fragment" ${HYOS_PLAT_KERNEL_FRAGMENT:-}
    make "${other_args[@]}" -j"$jobs" dtbs
    "$mkdtimg" cfg_create "$out/dtbo-$other.img" "$root/$table" -d "$build-dtbo-$other/$HYOS_PLAT_KERNEL_DTBO_DIR"
    dtbos+=("dtbo-$other.img")
done <<< "$HYOS_DEV_SHARED_TABLE"
cp -- "$build/arch/arm64/boot/Image" "$out/Image"
{
    printf 'source=%s\ncommit=%s\nseries=%s\ndevice=%s\n' "$kernel_url" \
        "$kernel_commit" "$series" "$device"
    [[ -z $device_series_dir ]] || printf 'device_patches=%s\n' "$HYOS_DEV_KERNEL_DEVICE_PATCHES"
    printf 'compiler=%s\n' "$("$C/clang" --version | sed -n 1p)"
    # awk reads the whole stream: grep -m1 would leave strings with SIGPIPE under pipefail.
    strings -n 8 "$out/Image" | awk '/Linux version/ && !found { print; found = 1 }'
} > "$out/origin.txt"
(cd "$out" && sha256sum Image dtb.img "${dtbos[@]}" > SHA256SUMS)
printf '%s\n' "$inputs" > "$out/inputs.sha256"
printf 'LineageOS kernel built: %s\n' "$out"
