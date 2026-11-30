#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# /cache must be a real directory, independent of /data and encryption.
set -Eeuo pipefail
cache="$HYOS_PARTITION_DIR/cache"
if [[ -L $cache ]]; then
    rm -- "$cache"
elif [[ -e $cache && ! -d $cache ]]; then
    printf 'Error: /cache is neither a directory nor a link at the root of system.\n' >&2
    exit 1
fi
mkdir -p -- "$cache"
chmod 0755 "$cache"
