#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# /efs must be a real directory at the root of system (sec_efs mount point).
set -Eeuo pipefail
efs="$HYOS_PARTITION_DIR/efs"
if [[ -L $efs || ( -e $efs && ! -d $efs ) ]]; then
    printf 'Error: /efs exists at the root of system, but is not a directory.\n' >&2
    exit 1
fi
mkdir -p -- "$efs"
chmod 0755 "$efs"
