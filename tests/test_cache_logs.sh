#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Validates the mount point without touching the contents of /data or of the existing cache.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
mkdir -p "$HYOS_OUT_DIR/tmp"
work=$(mktemp -d "$HYOS_OUT_DIR/tmp/test-cachelogs.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/data/cache"
printf 'keep\n' > "$work/data/cache/marker"
for target in y2s y2slte; do
    export HYOS_DEVICE="$target" HYOS_PARTITION_DIR="$work/$target"
    mkdir -p "$HYOS_PARTITION_DIR"
    ln -s "$work/data/cache" "$HYOS_PARTITION_DIR/cache"
    bash "$ROOT/platforms/exynos990/port/system/Persistent logs on cache/apply.sh"
    [[ -d $HYOS_PARTITION_DIR/cache && ! -L $HYOS_PARTITION_DIR/cache ]]
    [[ $(stat -c %a "$HYOS_PARTITION_DIR/cache") == 755 ]]
    grep -qx keep "$work/data/cache/marker"
    printf 'existing log\n' > "$HYOS_PARTITION_DIR/cache/log"
    bash "$ROOT/platforms/exynos990/port/system/Persistent logs on cache/apply.sh"
    grep -qx 'existing log' "$HYOS_PARTITION_DIR/cache/log"
done
export HYOS_PARTITION_DIR="$work/invalid"
mkdir -p "$HYOS_PARTITION_DIR"
printf 'do not remove\n' > "$HYOS_PARTITION_DIR/cache"
if bash "$ROOT/platforms/exynos990/port/system/Persistent logs on cache/apply.sh" > "$work/error.log" 2>&1; then exit 1; fi
grep -qx 'do not remove' "$HYOS_PARTITION_DIR/cache"
printf 'OK: real cache, both targets, original content preserved, reapplication and invalid type refused\n'
