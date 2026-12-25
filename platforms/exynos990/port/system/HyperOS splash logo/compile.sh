#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the splash for this device's panel and the up_param tool (scripts/up_param_build.sh, shared
# with vendor/HyperOS splash logo) and installs both in the system for the A/B OTA postinstall.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
built="$HYOS_OUT_DIR/up_param/$HYOS_DEVICE/current"
# The vendor part may have built it already in this run; the sources are checked by their hash.
want=$(cd "$ROOT/modules/exynos990/up_param" && sha256sum hyos_up_param.c splash/*.svg | sha256sum | cut -c1-64)
[[ -f $built/ORIGIN.txt && $(sed -n 's/^source=//p' "$built/ORIGIN.txt") == "$want" ]] ||
    bash "$ROOT/scripts/up_param_build.sh" "$HYOS_DEVICE" >&2
(cd "$built" && sha256sum --quiet -c SHA256SUMS) || fail "$built does not match its SHA256SUMS."
out="$HYOS_OUTPUT_DIR/system/system"
install -D -m 0755 -- "$built/vendor/bin/hyos_up_param" "$out/bin/hyos_up_param"
install -D -m 0644 -- "$built/vendor/etc/hyos990/splash/logo.jpg" "$out/etc/hyos990/splash/logo.jpg"
printf -- '- Splash: hyos_up_param and logo.jpg in the system for the OTA postinstall.\n' >&2
