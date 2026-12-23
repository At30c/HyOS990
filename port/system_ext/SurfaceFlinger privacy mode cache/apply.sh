#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: MiSurfaceFlingerImpl::setPrivacyMode caches the new mode when the Xiaomi composer
# extension is missing (03/12/2026, battery check, docs/battery-20261203.md).
#
# setPrivacyMode(Output const*) (system_ext/lib64/libmisurfaceflinger.so, 0x634c8) runs on every
# composition: it compares the privacy mode with the cached one ([x19, #1208]), logs "privacy mode
# changed", sends execMiCommands(1, 0, {mode}) to IMiHwcExtension and only then stores the mode
# (0x6369c). Without the extension (the Exynos composer has none, docs/mihwcextension-passblur.md)
# it branches to 0x636d0, logs "setPrivacyMode AidlIntf is null" and returns before the store, so
# the cached mode stays -1 and both lines repeat on every frame (8,963 times in 12 minutes).
# 0x636d0 is the nop of a relaxed adrp/add pair (nop; adr x1); it becomes the same store as
# 0x6369c ("str w20, [x19, #1208]"): the warning is logged once and the mode is cached. Nothing
# else changes: with the extension present the branch is never taken.
# Only the checked HyperOS libraries are patched (SHA-256): nezha OS4.0.5.0.XPACNXM and OS4.0.7.0.XPACNXM
# (23/12/2026: setPrivacyMode is the same code at the same addresses, only its bl targets moved with
# the PLT, so the three offsets below hold for both).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
lib="$HYOS_PARTITION_DIR/lib64/libmisurfaceflinger.so"
[[ -f $lib ]] || fail "libmisurfaceflinger.so missing: $lib"
known=(0c217134a3c1b82b630bfce4fc9f2b7b20d8197f75baf65319db0f1a25461e97   # OS4.0.5.0.XPACNXM
       62acac4a795f6363a9fad9725cd3734a3517e3569a30f6bd26084b8830dfc01a)  # OS4.0.7.0.XPACNXM
bytes() { od -An -tx1 -j "$(($1))" -N4 -- "$lib" | tr -d ' \n'; }
read -r sum _ < <(sha256sum -- "$lib")
[[ " ${known[*]} " == *" $sum "* ]] || fail "unexpected libmisurfaceflinger.so ($sum): check setPrivacyMode again."
[[ $(bytes 0x636d0) == 1f2003d5 ]] || fail 'expected nop at 0x636d0 not found.'
[[ $(bytes 0x6369c) == 74ba04b9 ]] || fail 'expected "str w20, [x19, #1208]" at 0x6369c not found.'
[[ $(bytes 0x635bc) == 68ba44b9 ]] || fail 'expected "ldr w8, [x19, #1208]" at 0x635bc not found.'
printf '\x74\xba\x04\xb9' | dd of="$lib" bs=1 seek=$((0x636d0)) conv=notrunc status=none
[[ $(bytes 0x636d0) == 74ba04b9 ]] || fail 'patch not written.'
printf -- '- libmisurfaceflinger: setPrivacyMode caches the mode without IMiHwcExtension.\n' >&2
