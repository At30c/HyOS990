#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail

relative=system/etc/permissions/android.hardware.fingerprint.xml
# Stock Samsung declaration, kept in configs/samsung-stock since 29/11/2026.
source_file="$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)/configs/samsung-stock/permissions/${relative##*/}"
target="$HYOS_PARTITION_DIR/$relative"

if [[ ! -f $source_file ]] || ! grep -Eq '<feature[[:space:]]+name="android\.hardware\.fingerprint"[[:space:]]*/>' "$source_file"; then
    printf 'Error: invalid stock fingerprint declaration: %s\n' "$source_file" >&2
    exit 1
fi
if [[ -L $target ]] || { [[ -e $target ]] && ! cmp -s -- "$source_file" "$target"; }; then
    printf 'Error: diverging fingerprint declaration: %s\n' "$target" >&2
    exit 1
fi
[[ -f $target ]] && exit 0
install -D -m 0644 -- "$source_file" "$target"
