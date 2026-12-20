#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS components that the LineageOS 24.0 vendor base lacks. Each part keeps its own script
# in a subdirectory and runs with the same environment:
#   bootctl/   AOSP boot control HAL from the LineageOS trees (scripts/bootctl_build.sh), for
#              virtual A/B (the LineageOS vendor is not A/B)
#   fingerprint/ HyOS990 fingerprint HAL (scripts/fingerprint_hal_build.sh), from the LineageOS Samsung
#              AIDL HAL, with the HyperOS finger events and the Xiaomi extension
#   vibrator/  HyOS990 vibrator HAL (scripts/vibrator_build.sh), from the LineageOS Samsung HAL, with
#              the whole cs40l2x wavetable and composition
# The Samsung vendor base parts (HIDL audio, Bluetooth A2DP, lights, vibrator, OpenMAX, Codec2)
# were removed on 29/11/2026 with the Samsung firmware; the LineageOS vendor ships its own.
set -Eeuo pipefail
# Each part needs the hardware in device.conf: bootctl for virtual A/B (AB), fingerprint for the
# Qualcomm ultrasonic sensor (FOD_SENSOR), vibrator for the Cirrus cs40l2x driver (HAPTICS).
for part in bootctl fingerprint vibrator; do
    case $part in
        bootctl) need=${HYOS_DEV_AB:-} want=virtual ;;
        fingerprint) need=${HYOS_DEV_FOD_SENSOR:-} want=qbt2000 ;;
        vibrator) need=${HYOS_DEV_HAPTICS:-} want=cs40l25 ;;
    esac
    if [[ $need != "$want" ]]; then
        printf -- "- LineageOS: %s skipped (device.conf does not have %s)\n" "$part" "$want"
        continue
    fi
    printf -- '- LineageOS: %s\n' "$part"
    bash "$HYOS_MODULE_DIR/$part/apply.sh"
done
