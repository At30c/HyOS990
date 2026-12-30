#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Sets bit 0x4 (edge mode) and clears bit 0x40 (remove the edge settings) of ro.vendor.touchfeature.type in
# the ODM build.prop (module.conf). Without the property in the donor ODM, it adds the edge mode bit alone.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
prop=$HYOS_PARTITION_DIR/etc/build.prop
[[ -f $prop ]] || fail "ODM build.prop missing: $prop"
n=$(grep -c '^ro\.vendor\.touchfeature\.type=' "$prop" || true)
if (( n == 0 )); then
    printf 'ro.vendor.touchfeature.type=4\n' >> "$prop"
    printf -- '- Edge touch: ro.vendor.touchfeature.type set to 4 (not in the donor ODM).\n' >&2
    exit 0
fi
(( n == 1 )) || fail "ro.vendor.touchfeature.type appears $n times in the ODM build.prop."
value=$(sed -n 's/^ro\.vendor\.touchfeature\.type=\([0-9][0-9]*\)$/\1/p' "$prop")
[[ -n $value ]] || fail 'ro.vendor.touchfeature.type is not a decimal number.'
new=$(( (value | 0x4) & ~0x40 ))
sed "s/^ro\\.vendor\\.touchfeature\\.type=.*/ro.vendor.touchfeature.type=$new/" "$prop" > "$prop.new"
cat -- "$prop.new" > "$prop"; rm -f -- "$prop.new"
printf -- '- Edge touch: ro.vendor.touchfeature.type %s -> %s (edge mode on, edge settings kept).\n' "$value" "$new" >&2
