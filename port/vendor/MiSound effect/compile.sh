#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the HyOS990 MiSound effect (src/misound_hyos.c, src/misound_dsp.c) for ARM32 (the 32-bit
# effects HAL of the Exynos 9611) and ARM64 (the Exynos 990), with the NDK pinned in the catalog
# (audio group), and installs it into vendor/lib{,64}/soundfx.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
hyos_audio_ndk_ok || fail 'audio NDK missing; run scripts/dependencies.sh install audio.'
cc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
src="$HYOS_MODULE_DIR/src"
mkdir -p -- "$HYOS_BUILD_DIR"
for pair in "armv7a-linux-androideabi30 lib" "aarch64-linux-android30 lib64"; do
    read -r target dir <<< "$pair"
    out="$HYOS_BUILD_DIR/$dir/libmisoundfx_hyos.so"
    mkdir -p -- "${out%/*}"
    "$cc" --target="$target" -std=gnu11 -O2 -fPIC -shared -Wall -Wextra -Werror -fvisibility=hidden \
        -Wl,--no-undefined -Wl,-soname,libmisoundfx_hyos.so -Wl,--build-id=sha1 \
        -o "$out" "$src/misound_hyos.c" "$src/misound_dsp.c" -llog -lm
    # Only the effect library table is exported, and nothing outside the NDK system libraries is needed.
    exported=$(readelf -W --dyn-syms "$out" | awk '$5 == "GLOBAL" && $7 != "UND" {print $8}')
    [[ $exported == AELI ]] || fail "unexpected exported symbols in $dir: $exported"
    needed=$(readelf -dW "$out" | sed -n 's/.*(NEEDED).*\[\(.*\)\]/\1/p' | sort | tr '\n' ' ')
    [[ $needed == 'libc.so libdl.so liblog.so libm.so ' || $needed == 'libc.so liblog.so libm.so ' ]] || \
        fail "unexpected dependencies in $dir: $needed"
    mkdir -p -- "$HYOS_OUTPUT_DIR/vendor/$dir/soundfx"
    install -m 0644 -- "$out" "$HYOS_OUTPUT_DIR/vendor/$dir/soundfx/libmisoundfx_hyos.so"
done
printf -- '- MiSound effect: libmisoundfx_hyos.so built for ARM32 and ARM64.\n' >&2
