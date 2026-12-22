#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 MiSound effect (port/vendor/MiSound effect): builds the library for the host and drives
# it through AELI with the MiSound parameter formats (equalizer gains, limiter ceiling, fades,
# 16-bit path, saved state), then, with the audio NDK installed, runs the module's compile.sh for
# ARM32 and ARM64 and checks the exported symbols.
set -Eeuo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
source "$root/scripts/dependencies.sh"
module="$root/port/vendor/MiSound effect"
mkdir -p "$HYOS_OUT_DIR/tests"
work=$(mktemp -d "$HYOS_OUT_DIR/tests/misound-effect.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
cc=$(command -v cc || command -v clang || true)
[[ -n $cc ]] || { echo 'Error: no host C compiler' >&2; exit 1; }

mkdir -p "$work/state"
"$cc" -std=gnu11 -O2 -Wall -Wextra -Werror -DHYOS_HOST_TEST "-DMISOUND_STATE_DIR=\"$work/state\"" \
    -I"$module/src" -o "$work/host" "$module/src/misound_hyos.c" "$module/src/misound_dsp.c" \
    "$root/tests/misound_effect_host.c" -lm -lpthread
"$work/host" write "$work/state"
"$work/host" reload "$work/state"

if hyos_audio_ndk_ok; then
    HYOS_ROOT_DIR=$root HYOS_MODULE_DIR=$module HYOS_BUILD_DIR="$work/build" HYOS_OUTPUT_DIR="$work/out" \
        bash "$module/compile.sh"
    for pair in "lib ARM" "lib64 AArch64"; do
        read -r dir arch <<< "$pair"
        so="$work/out/vendor/$dir/soundfx/libmisoundfx_hyos.so"
        readelf -h "$so" | grep -q "Machine:.*$arch" || { echo "Error: $so is not $arch" >&2; exit 1; }
    done
    echo 'ARM32 and ARM64 libraries built.'
else
    echo 'Audio NDK missing: ARM builds skipped.'
fi
echo 'test_misound_effect: OK'
