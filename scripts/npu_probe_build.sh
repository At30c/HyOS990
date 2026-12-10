#!/usr/bin/env bash
# HyOS990: builds the EDEN NPU probe (modules/exynos990/npu/eden_probe.c) with the pinned NDK.
# By At30c, GPL-3.0-or-later. The probe loads the Samsung EDEN libraries of the vendor at run time
# (dlopen), so it links only libc and libdl. Output: out/npu/eden_probe.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
out_dir=''
while (( $# )); do
    case $1 in
        --output)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            out_dir=$2; shift 2 ;;
        --help|-h) echo 'Usage: bash scripts/npu_probe_build.sh [--output DIR]'; exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
hyos_check_dependencies camera build
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/npu}")
[[ $out_dir != / && $out_dir != "$root" ]] || exit 2
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64"
module="$root/modules/exynos990/npu"
mkdir -p "$out_dir"
"$tc/bin/aarch64-linux-android$HYOS_CAMERA_API-clang" -std=gnu11 -O2 -Wall -Wextra -Werror \
    -fPIE -pie -I "$module" -o "$out_dir/eden_probe.tmp" "$module/eden_probe.c" -ldl
"$tc/bin/llvm-strip" "$out_dir/eden_probe.tmp"
mv -f -- "$out_dir/eden_probe.tmp" "$out_dir/eden_probe"
printf 'Built %s\n' "$out_dir/eden_probe"
