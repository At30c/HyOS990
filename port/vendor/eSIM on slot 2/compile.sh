#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds modules/exynos990/sehradio_raw/sehradio_aidl.cpp for ARM64 (vendor/bin/hyos_esim) with the
# NDK of the catalog audio group. The LineageOS 24.0 RIL publishes the Samsung OEM interface as AIDL
# (ISehRadioBridge), so the binary is built against the LLNDK libbinder_ndk/liblog of the port
# system (no VNDK on this vendor) and checked against them and Bionic. (The HIDL ISehRadio client
# for the Samsung vendor was removed on 29/11/2026 with the Samsung firmware.)
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_audio_ndk_ok || fail 'audio NDK missing; run scripts/dependencies.sh install audio.'
tc="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin"
binder="$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0/frameworks/native/libs/binder/ndk"
[[ -f $binder/include_platform/android/binder_manager.h ]] || \
    fail 'Binder NDK headers missing; run scripts/audio_sources.sh deps.'
system_lib="$HYOS_PORT_DIR/system/system/lib64"
mkdir -p -- "$HYOS_BUILD_DIR/link"
for lib in libbinder_ndk.so liblog.so; do
    [[ -f $system_lib/$lib ]] || fail "system library missing: $lib"
    cp -- "$system_lib/$lib" "$HYOS_BUILD_DIR/link/"
done
binary="$HYOS_BUILD_DIR/hyos_esim"
"$tc/aarch64-linux-android33-clang++" -std=c++17 -O2 -Wall -fno-rtti -fno-exceptions \
    -I "$binder/include_platform" -I "$binder/include_ndk" \
    "$ROOT/modules/exynos990/sehradio_raw/sehradio_aidl.cpp" -static-libstdc++ \
    -Wl,--no-undefined -Wl,--build-id=sha1 "$HYOS_BUILD_DIR"/link/{libbinder_ndk,liblog}.so -o "$binary"
required=$("$tc/llvm-readelf" --dyn-syms -W "$binary" | \
    awk '$7 == "UND" && $5 == "GLOBAL" { sub(/@.*/, "", $8); print $8 }' | LC_ALL=C sort -u)
available=$("$tc/llvm-readelf" --dyn-syms -W "$system_lib"/{libbinder_ndk,liblog}.so \
    "$system_lib"/bootstrap/libc.so "$system_lib"/bootstrap/libdl.so "$system_lib"/bootstrap/libm.so 2>/dev/null | \
    awk '$7 != "UND" && ($5 == "GLOBAL" || $5 == "WEAK") { sub(/@.*/, "", $8); print $8 }' | LC_ALL=C sort -u)
missing=$(LC_ALL=C comm -23 <(printf '%s\n' "$required") <(printf '%s\n' "$available"))
[[ -z $missing ]] || fail "symbols missing from the LLNDK libraries or Bionic: $missing"
mkdir -p -- "$HYOS_OUTPUT_DIR/vendor/bin"
install -m 0755 -- "$binary" "$HYOS_OUTPUT_DIR/vendor/bin/hyos_esim"
printf -- '- eSIM: hyos_esim (AIDL ISehRadioBridge) built (ARM64) and checked against the LLNDK.\n' >&2
