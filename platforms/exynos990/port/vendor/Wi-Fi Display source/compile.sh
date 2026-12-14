#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds modules/exynos990/wfd with scripts/wfd_build.sh against this port (service, audio HAL
# module, RC, VINTF fragment, audio policy module) and installs the published vendor tree.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
source "$ROOT/scripts/dependencies.sh"
# Default output (out/wfd/<device>): wfd_build.sh refuses an output inside the port.
out="$HYOS_OUT_DIR/wfd/$HYOS_DEVICE"
bash "$ROOT/scripts/wfd_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" >&2 ||
    fail 'WFD build failed.'
[[ -d $out/current/vendor ]] || fail 'WFD build published nothing.'
mkdir -p -- "$HYOS_OUTPUT_DIR"
cp -R -- "$out/current/vendor" "$HYOS_OUTPUT_DIR/"
printf -- '- Wi-Fi Display: session service and audio HAL module built (ARM64).\n' >&2
