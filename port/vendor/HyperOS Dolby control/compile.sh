#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds src/dap_hyos.c for ARM32 (the effects HAL is 32-bit) and ARM64, with the NDK
# pinned in the catalog (audio group), and installs it into vendor/lib{,64}/soundfx.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_audio_ndk_ok || fail 'audio NDK missing; run scripts/dependencies.sh install audio.'
cc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin/clang"
src="$HYOS_MODULE_DIR/src/dap_hyos.c"
mkdir -p -- "$HYOS_BUILD_DIR"
for pair in "armv7a-linux-androideabi30 lib" "aarch64-linux-android30 lib64"; do
    read -r target dir <<< "$pair"
    out="$HYOS_BUILD_DIR/$dir/libswdap_hyos.so"
    mkdir -p -- "${out%/*}"
    "$cc" --target="$target" -O2 -fPIC -shared -Wall -Wextra -Werror -fvisibility=hidden \
        -Wl,--no-undefined -Wl,-soname,libswdap_hyos.so -Wl,--build-id=sha1 \
        -o "$out" "$src" -llog -ldl -lm
    # Only the effect library table is exported.
    exported=$(readelf -W --dyn-syms "$out" | awk '$5 == "GLOBAL" && $7 != "UND" {print $8}')
    [[ $exported == AELI ]] || fail "unexpected exported symbols in $dir: $exported"
    readelf -dW "$out" | grep -qF 'libc++' && fail "libc++ dependency in $dir"
    mkdir -p -- "$HYOS_OUTPUT_DIR/vendor/$dir/soundfx"
    install -m 0644 -- "$out" "$HYOS_OUTPUT_DIR/vendor/$dir/soundfx/libswdap_hyos.so"
done
printf -- '- Dolby: libswdap_hyos.so built for ARM32 and ARM64.\n' >&2
