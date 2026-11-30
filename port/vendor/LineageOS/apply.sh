#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS components that the LineageOS 24.0 vendor base lacks. Each part keeps its own script
# in a subdirectory and runs with the same environment:
#   bootctl/   AOSP boot control HAL from the LineageOS trees (scripts/bootctl_build.sh), for
#              virtual A/B (the LineageOS vendor is not A/B)
# The Samsung vendor base parts (HIDL audio, Bluetooth A2DP, lights, vibrator, OpenMAX, Codec2)
# were removed on 29/11/2026 with the Samsung firmware; the LineageOS vendor ships its own.
set -Eeuo pipefail
for part in bootctl; do
    printf -- '- LineageOS: %s\n' "$part"
    bash "$HYOS_MODULE_DIR/$part/apply.sh"
done
