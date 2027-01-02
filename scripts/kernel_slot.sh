#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: kernel slot images for the ShitBootloader loader (01/12/2026).
# By At30c, GPL-3.0-or-later.
#
# The boot partition holds the ShitBootloader (separate repository, HYOS_SBL_DIR, default
# ../ShitBootloader) with the TEE-less loader kernel (scripts/lineage_kernel.sh --loader). It kexecs
# the real kernel of the system slot from /mnt/rescue/hyos990-boot/boot_<slot>.img (prism). This
# script builds both images from the current kernel and port:
#   <output>/kernel-slot/boot_slot.img  real kernel boot.img (port fstab, HyperOS first stage) wrapped by
#                                       the SBL, trimmed to its sections (no AVB padding)
#   <output>/kernel-slot/loader.img     loader kernel with the same ramdisk, for the boot partition
#                                       (also carried in system/etc/hyos990/loader.img: the vendor rescue
#                                       module installs it in boot after a confirmed boot, 0.2.5)
# and, with --install, puts boot_slot.img and loader.img over the placeholders of port/system/Kernel slots for the
# ShitBootloader (system/etc/hyos990/boot_slot.img, loader.img), before the images stage builds system.img.
#
# Usage: bash scripts/kernel_slot.sh DEVICE --port DIR --kernel DIR --boot-base IMG --output DIR [--install|--slot-only]
#   --slot-only builds only boot_slot.img (a test kernel for the slot): no loader kernel, no loader.img
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
fail() { echo "Error: $*" >&2; exit 1; }
device='' port='' kernel='' boot_base='' output='' install=false slot_only=false
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --port|--kernel|--boot-base|--output)
            (( $# >= 2 )) || fail "missing value for $1"
            case $1 in --port) port=$2 ;; --kernel) kernel=$2 ;; --boot-base) boot_base=$2 ;; --output) output=$2 ;; esac
            shift 2 ;;
        --install) install=true; shift ;;
        --slot-only) slot_only=true; shift ;;
        *) fail "unknown option: $1" ;;
    esac
done
[[ -n $device && -d $port && -d $kernel && -f $boot_base && -n $output ]] || fail 'missing device, --port, --kernel, --boot-base or --output.'
! { $install && $slot_only; } || fail '--install needs the loader too: not with --slot-only.'
placeholder="$port/fs/system/system/etc/hyos990/boot_slot.img"
loader_placeholder="$port/fs/system/system/etc/hyos990/loader.img"
[[ -e $placeholder ]] || fail "the port has no kernel slot placeholder ($placeholder); module disabled?"
[[ -e $loader_placeholder ]] || fail "the port has no loader placeholder ($loader_placeholder); module out of date?"
sbl=${HYOS_SBL_DIR:-"$root/../ShitBootloader"}
[[ -f $sbl/scripts/build.sh && -f $sbl/src/slots.c ]] || fail "ShitBootloader not found in $sbl (HYOS_SBL_DIR)."
grep -q 'loader-kernel' "$sbl/scripts/build.sh" || fail "the ShitBootloader in $sbl has no loader mode."
fw="$port/fs/vendor/firmware"
for f in cs40l25a.wmfw cs40l20.bin cs40l25a_exc.bin; do [[ -f $fw/$f ]] || fail "vibrator firmware missing: $fw/$f"; done

dest="$output/kernel-slot"
mkdir -p -- "$dest"
work=$(mktemp -d "$dest/.work.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

# 1. Loader kernel (incremental, own objects). Its output goes to <output>/kernel-slot/loader-kernel.log and the
# run logs, not to the terminal (02/01/2027, owner's request: the first z3s build printed ~3600 make lines there);
# the terminal gets its result line, or the end of the log when it fails.
if ! $slot_only; then
    loader_log="$dest/loader-kernel.log" status=0
    bash "$root/scripts/lineage_kernel.sh" "$device" --loader > "$loader_log" 2>&1 < /dev/null || status=$?
    declare -A seen=()
    for f in "${HYOS_RUN_LOG:-}" "${HYOS_TOP_LOG:-}"; do
        [[ -n $f && -f $f && -z ${seen[$f]+x} ]] || continue
        seen[$f]=1
        { printf '### loader kernel: output (%s)\n' "$loader_log"; cat -- "$loader_log"; printf '### loader kernel: end (exit %s)\n' "$status"; } >> "$f"
    done
    if (( status != 0 )); then
        printf '  Loader kernel build failed (exit %s). Last lines of %s:\n' "$status" "$loader_log" >&2
        tail -n 40 -- "$loader_log" | sed 's/^/    /' >&2
        fail 'loader kernel build failed.'
    fi
    result=$(grep -E '^(Kernel unchanged|Loader kernel built)' "$loader_log" | tail -n 1 || true)
    printf -- '- Loader kernel: %s (log: %s)\n' "${result:-built}" "$loader_log" >&2
    loader_image="$HYOS_OUT_DIR/kernel/out-lineage/$device-loader/Image"
    [[ -f $loader_image ]] || fail "loader kernel missing: $loader_image"
fi

# 2. Real kernel boot.img, exactly as the packages build it (kernel ZIP format, own output).
bash "$root/scripts/package.sh" build --device "$device" --port "$port" --kernel "$kernel" \
    --boot-base "$boot_base" --format kernel --output "$work/pkg" >&2
zip=$(ls "$work"/pkg/HyOS990_kernel_*.zip 2>/dev/null | head -1)
[[ -f $zip ]] || fail 'package.sh produced no kernel ZIP.'
unzip -q -o -- "$zip" boot.img -d "$work"

# 3. SBL builds: slot image (real kernel) and loader (boot partition).
export SBL_NDK_DIR="${SBL_NDK_DIR:-$HYOS_TOOLS_DIR/audio/ndk-r25c}"
fwargs=(--firmware "$fw/cs40l25a.wmfw" --firmware "$fw/cs40l20.bin" --firmware "$fw/cs40l25a_exc.bin")
bash "$sbl/scripts/build.sh" --base "$work/boot.img" --out "$work/slot" "${fwargs[@]}" >&2
$slot_only || bash "$sbl/scripts/build.sh" --base "$work/boot.img" --out "$work/loader" --loader-kernel "$loader_image" "${fwargs[@]}" >&2
slot_img=$(ls "$work"/slot/ShitBootloader_*.img | head -1)
loader_img=$($slot_only || ls "$work"/loader/ShitBootloader_loader_*.img | head -1)
[[ -f $slot_img ]] && { $slot_only || [[ -f $loader_img ]]; } || fail 'ShitBootloader build output missing.'

# 4. The slot image only needs its sections (boot.img header v2): header page, kernel, ramdisk,
#    second, recovery DTBO and DTB, each padded to the page size. The AVB padding to the partition
#    size is dropped (the loader never verifies it).
u32() { od -An -tu4 -j"$2" -N4 -- "$1" | tr -d ' '; }
page=$(u32 "$slot_img" 36)
[[ $(head -c 8 -- "$slot_img") == 'ANDROID!' && $(u32 "$slot_img" 40) == 2 && $page == 2048 ]] || fail 'unexpected slot boot.img header.'
pad() { echo $(( ($1 + page - 1) / page * page )); }
size=$(( page + $(pad "$(u32 "$slot_img" 8)") + $(pad "$(u32 "$slot_img" 16)") + $(pad "$(u32 "$slot_img" 24)") \
    + $(pad "$(u32 "$slot_img" 1632)") + $(pad "$(u32 "$slot_img" 1648)") ))
head -c "$size" -- "$slot_img" > "$work/boot_slot.img"
mv -f -- "$work/boot_slot.img" "$dest/boot_slot.img"
if $slot_only; then
    (cd -- "$dest" && sha256sum boot_slot.img > SHA256SUMS)
    printf -- '- kernel slot image: %s (%s bytes)\n' "$dest/boot_slot.img" "$size" >&2
    exit 0
fi
cp -f -- "$loader_img" "$dest/loader.img"
(cd -- "$dest" && sha256sum boot_slot.img loader.img > SHA256SUMS)
printf -- '- kernel slot image: %s (%s bytes)\n- loader boot.img:   %s\n' "$dest/boot_slot.img" "$size" "$dest/loader.img" >&2

if $install; then
    cp -f -- "$dest/boot_slot.img" "$placeholder"
    cp -f -- "$dest/loader.img" "$loader_placeholder"
    printf -- "- installed in the port: %s, %s\n" "${placeholder#"$port/"}" "${loader_placeholder#"$port/"}" >&2
fi
