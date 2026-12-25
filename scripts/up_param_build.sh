#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: the boot splash for the Samsung bootloader (logo.jpg in up_param) and the tool that puts it
# there (modules/exynos990/up_param). By At30c, GPL-3.0-or-later.
#
# Builds into out/up_param/<device>/current/:
#   vendor/bin/hyos_up_param               static arm64 (NDK r25c, API 30)
#   vendor/etc/hyos990/splash/logo.jpg     modules/exynos990/up_param/splash/splash.svg at the panel
#                                          size (PANEL_WIDTH x PANEL_HEIGHT of device.conf)
# plus SHA256SUMS and ORIGIN.txt. The splash is drawn for 1440x3200 (9:20) and scaled; another aspect
# is refused. It is encoded as the stock logo.jpg of the S20+ 5G is: baseline JPEG, 8-bit YCbCr 4:4:4,
# full screen (docs/splash-logo.md), and checked with a host build of the tool (out/up_param/host/).
#
# Usage: bash scripts/up_param_build.sh DEVICE [--output DIR]
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

device=${1:-}; [[ -n $device && $device != -* ]] || fail 'usage: scripts/up_param_build.sh DEVICE [--output DIR]'
shift
out_dir=''
while (($#)); do
    case $1 in
        --output) out_dir=${2:?}; shift 2 ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_check_dependencies splash build
hyos_load_device "$device" || fail "invalid device: $device"
w=${HYOS_DEV_PANEL_WIDTH:-} h=${HYOS_DEV_PANEL_HEIGHT:-}
[[ $w =~ ^[0-9]+$ && $h =~ ^[0-9]+$ ]] || fail "PANEL_WIDTH and PANEL_HEIGHT missing from devices/$device/device.conf."
(( w * 3200 == h * 1440 )) || fail "the splash is drawn for 9:20 (1440x3200); the panel of $device is ${w}x$h."

src="$root/modules/exynos990/up_param"
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/up_param/$device}")
host="$HYOS_OUT_DIR/up_param/host"
mkdir -p "$out_dir" "$host"
work=$(mktemp -d "$out_dir/.work.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

cflags=(-std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror)
gcc "${cflags[@]}" -o "$host/hyos_up_param" "$src/hyos_up_param.c"
ndk_bin="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin"
mkdir -p "$work/vendor/bin" "$work/vendor/etc/hyos990/splash"
"$ndk_bin/aarch64-linux-android30-clang" "${cflags[@]}" -static -o "$work/vendor/bin/hyos_up_param" "$src/hyos_up_param.c"
"$ndk_bin/llvm-strip" "$work/vendor/bin/hyos_up_param"
file -b "$work/vendor/bin/hyos_up_param" | grep -q 'ARM aarch64.*statically linked' || fail 'hyos_up_param is not a static arm64 binary.'

# rsvg-convert resolves the parts of splash.svg next to it; quality 95 without subsampling, as the stock
# logo (no restart markers, standard Huffman tables: both kinds are drawn by this bootloader).
rsvg-convert -w "$w" -h "$h" -b '#000000' "$src/splash/splash.svg" -o "$work/splash.png"
pngtopnm "$work/splash.png" > "$work/splash.ppm"
cjpeg -quality 95 -sample 1x1 -baseline -outfile "$work/vendor/etc/hyos990/splash/logo.jpg" "$work/splash.ppm"
"$host/hyos_up_param" check "$work/vendor/etc/hyos990/splash/logo.jpg" --expect "${w}x$h" >&2
rm -f -- "$work/splash.png" "$work/splash.ppm"

{
    printf 'device=%s\npanel=%sx%s\n' "$device" "$w" "$h"
    printf 'source=%s\n' "$(cd "$src" && sha256sum hyos_up_param.c splash/*.svg | sha256sum | cut -c1-64)"
    printf 'ndk=%s\n' "$HYOS_AUDIO_NDK_VERSION"
} > "$work/ORIGIN.txt"
(cd "$work" && find vendor -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS)
rm -rf -- "${out_dir:?}/current"
mv -- "$work" "$out_dir/current"; trap - EXIT
echo "Splash and up_param tool for $device in $out_dir/current:" >&2
cat -- "$out_dir/current/SHA256SUMS" >&2
