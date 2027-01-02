#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: the LineageOS 24.0 y2s HWC3 (android.hardware.composer.hwc3-service.slsi over libexynosdisplay.so) reports
# CONFIG_GROUP 0 for every mode. The HyperOS SurfaceFlinger tells resolutions apart by group, as on the Xiaomi
# Qualcomm phones (one group per resolution): choosing 60 Hz at FHD+ made its scheduler propose mode 0 (1440x3200
# 60 Hz), "applyRefreshRateSelectorPolicy: Preferred mode 0 is disallowed", and the panel stayed at 120 Hz
# (27/12/2026, docs/refresh-rate-120hz.md). The CONFIG_GROUP case of ExynosDisplay::getDisplayAttribute
# (vaddr 0x65658) returns the width >> 8 instead of the groupId field: 4 for 1080x2400, 5 for 1440x3200 (the Xiaomi
# filter reads the group as one byte, so it has to stay below 256). The HWC keeps its own groupId for mode changes.
# Tested on the S20+ with a bind mount: 60/120 Hz at FHD+ and FHD+/QHD+ switch modes, no refused policy.
# The LineageOS z3s build (S20 Ultra, 01/01/2027) has the same getDisplayAttribute at the same offset: its library
# only differs in string and PLT addresses elsewhere (checked with llvm-objdump), so the same 16 bytes apply.
# By At30c.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
lib="$HYOS_PARTITION_DIR/lib64/libexynosdisplay.so"
[[ -f $lib && ! -L $lib ]] || fail "libexynosdisplay.so missing: $lib"
sum=$(sha256sum < "$lib" | cut -c1-64)
case $sum in
    ae60ade388b9d9ae66fcb24f41e224704e6c300c6dc77330f4e95e8d623ce6d8) patched=f0aafe00b0a1a7477c3898c1bfff53b5da6f96a88a3d1cc9930c3679e1a56f15 ;;  # y2s 20261219
    bc10f6e125b0a0691ae997e18e4a1b2e8bc53e8f82bc56300660cd30108ec377) patched=6d268f66c35fe2aa31f2a9fc9e34855bdbcea1d8fad0302457decac6e96b88b1 ;;  # z3s 20261220
    f0aafe00b0a1a7477c3898c1bfff53b5da6f96a88a3d1cc9930c3679e1a56f15|6d268f66c35fe2aa31f2a9fc9e34855bdbcea1d8fad0302457decac6e96b88b1)
        fail 'libexynosdisplay.so is already patched (applied twice?)' ;;
    *) fail "unknown libexynosdisplay.so ($sum): find the CONFIG_GROUP load of getDisplayAttribute again" ;;
esac
# ldr w8, [x8, #52] (groupId); mov w0, wzr; str w8, [x3]; b: the original CONFIG_GROUP case.
[[ $(od -A n -t x1 -v -j $((0x65658)) -N 16 "$lib" | tr -d ' \n') == 083540b9e0031f2a680000b9eeffff17 ]] ||
    fail 'libexynosdisplay.so: the CONFIG_GROUP case is not at 0x65658'
tmp="$lib.hyos.$$"
cp -- "$lib" "$tmp"
# ldr w8, [x8, #36] (width); lsr w8, w8, #8; str w8, [x3]; b 0x65720 (w0 = 0, return): file offset 0x65658.
printf '\x08\x25\x40\xb9\x08\x7d\x08\x53\x68\x00\x00\xb9\x2f\x00\x00\x14' |
    dd of="$tmp" bs=1 seek=$((0x65658)) conv=notrunc status=none
[[ $(sha256sum < "$tmp" | cut -c1-64) == "$patched" ]] || { rm -f -- "$tmp"; fail 'patched libexynosdisplay.so differs from the tested one'; }
chmod --reference="$lib" -- "$tmp"
mv -- "$tmp" "$lib"
echo 'libexynosdisplay.so: one config group per resolution.'
