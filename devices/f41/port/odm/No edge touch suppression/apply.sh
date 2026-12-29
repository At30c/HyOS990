#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Clears bit 0x4 (edge mode) of ro.vendor.touchfeature.type in the ODM build.prop (module.conf).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
prop=$HYOS_PARTITION_DIR/etc/build.prop
[[ -f $prop ]] || fail "ODM build.prop missing: $prop"
n=$(grep -c '^ro\.vendor\.touchfeature\.type=' "$prop" || true)
if (( n == 0 )); then
    printf -- '- Edge touch: the donor ODM does not set ro.vendor.touchfeature.type; nothing to clear.\n' >&2
    exit 0
fi
(( n == 1 )) || fail "ro.vendor.touchfeature.type appears $n times in the ODM build.prop."
value=$(sed -n 's/^ro\.vendor\.touchfeature\.type=\([0-9][0-9]*\)$/\1/p' "$prop")
[[ -n $value ]] || fail 'ro.vendor.touchfeature.type is not a decimal number.'
new=$(( value & ~4 ))
sed "s/^ro\\.vendor\\.touchfeature\\.type=.*/ro.vendor.touchfeature.type=$new/" "$prop" > "$prop.new"
cat -- "$prop.new" > "$prop"; rm -f -- "$prop.new"
printf -- '- Edge touch: ro.vendor.touchfeature.type %s -> %s (edge mode bit cleared).\n' "$value" "$new" >&2
