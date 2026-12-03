#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The HyperOS build.prop sets media.settings.xml=/vendor/etc/media_profiles_vendor.xml; the
# LineageOS vendor ships media_profiles_V1_0.xml only, so zygote aborts in the CamcorderProfile
# preload (MediaProfiles.cpp CHECK fopen; 27/11/2026, out/logs/lineage-boot-20261127T0147).
# Same link as vendor/Samsung multimedia compatibility (17/11/2026); a regular file is kept.
set -Eeuo pipefail
source_file=$HYOS_PARTITION_DIR/etc/media_profiles_V1_0.xml
target=$HYOS_PARTITION_DIR/etc/media_profiles_vendor.xml
[[ -f $source_file ]] || { echo 'Error: LineageOS media_profiles_V1_0.xml missing.' >&2; exit 1; }
[[ ! -e $target || -L $target ]] || { echo 'Error: existing media_profiles_vendor.xml will not be overwritten.' >&2; exit 1; }
if [[ ! -L $target || $(readlink -- "$target") != media_profiles_V1_0.xml ]]; then
    rm -f -- "$target"
    ln -s media_profiles_V1_0.xml "$target"
fi
