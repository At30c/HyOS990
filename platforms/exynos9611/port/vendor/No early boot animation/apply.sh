#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The LineageOS init.exynos9611.rc starts the boot animation in "on late-fs" ("start bootanim",
# "class_start animation"), before /data and the APEXes are mounted, to show it while the storage is
# decrypted. The HyperOS surfaceflinger.rc puts SurfaceFlinger in class animation, so it started then in
# the bootstrap mount namespace (4 APEXes) and never left it: its libfolme needs libandroid, which needs
# libcom.android.tethering.connectivity_native.so of the tethering APEX, and every start ended with
# "exited with status 1" (Galaxy M21s, 20/12/2026). The AOSP SurfaceFlinger of LineageOS does not link
# libandroid. Without these two lines the animation and SurfaceFlinger start with class core after the
# default mount namespace, as on the Exynos 990.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
n=0
for rc in "$HYOS_PARTITION_DIR"/etc/init/init.*.rc; do
    [[ -f $rc ]] || continue
    c=$(perl -ne '$s = /^on / ? (/^on late-fs\s*$/ ? 1 : 0) : $s; $n++ if $s && /^\s+(start bootanim|class_start animation)\s*$/; END { print $n + 0 }' "$rc")
    (( c )) || continue
    perl -i -pe '$s = /^on / ? (/^on late-fs\s*$/ ? 1 : 0) : $s; s/^(\s+)(start bootanim|class_start animation)\s*$/$1# HyOS990: $2 (port\/vendor\/No early boot animation)\n/ if $s' "$rc"
    printf -- '- %s: %d line(s) commented\n' "${rc##*/}" "$c" >&2
    n=$((n + c))
done
(( n )) || fail 'no early boot animation found in the vendor init (layout changed?).'
