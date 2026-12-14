#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the Exynos MIVI adapter and service against this port (scripts/micam_adapter_build.sh)
# and installs the MIVI stack (scripts/micam_stack.sh): adapter, service, hyos_micam.conf, the rodin
# libraries the vendor lacks (rodin's libui in vendor/lib64/mivi for the service alone), the rodin
# /odm/etc/camera configuration and our stream configuration for the Samsung HAL.
set -Eeuo pipefail
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
port=${HYOS_PORT_DIR%/fs}
bash "$ROOT/scripts/micam_adapter_build.sh" "$HYOS_DEVICE" --port-dir "$port" >&2
adapter="$HYOS_OUT_DIR/micam-adapter/$HYOS_DEVICE/current"
bash "$ROOT/scripts/micam_stack.sh" "$HYOS_DEVICE" --port-dir "$port" --adapter "$adapter" \
    --output "$HYOS_OUTPUT_DIR" --manifest "$HYOS_BUILD_DIR/MANIFEST.txt" >&2
mkdir -p "$HYOS_OUTPUT_DIR/vendor/etc/hyos_micam"
# Origin, licenses and the list of the Xiaomi files; rodin-blob.conf: the blob source (device, region,
# HyperOS version, vendor build and timestamp of blobs/rodin).
install -m 0644 -- "$adapter/ORIGIN.txt" "$adapter/NOTICE" "$HYOS_BUILD_DIR/MANIFEST.txt" \
    "$HYOS_OUTPUT_DIR/vendor/etc/hyos_micam/"
install -m 0644 -- "$(bash "$ROOT/scripts/blobs.sh" path rodin 2>/dev/null)/device-blob.conf" \
    "$HYOS_OUTPUT_DIR/vendor/etc/hyos_micam/rodin-blob.conf"
# nezha-blob.conf: the source of the rear portrait plugins (blobs/nezha).
install -m 0644 -- "$(bash "$ROOT/scripts/blobs.sh" path nezha 2>/dev/null)/device-blob.conf" \
    "$HYOS_OUTPUT_DIR/vendor/etc/hyos_micam/nezha-blob.conf"
printf -- '- Camera: Xiaomi MIVI stack built and installed (%s).\n' "$(du -sh "$HYOS_OUTPUT_DIR" | cut -f1)" >&2
