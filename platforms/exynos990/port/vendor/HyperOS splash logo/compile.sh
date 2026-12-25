#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds the splash for this device's panel and the up_param tool (scripts/up_param_build.sh,
# modules/exynos990/up_param) and installs both in the vendor.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
bash "$ROOT/scripts/up_param_build.sh" "$HYOS_DEVICE" >&2
built="$HYOS_OUT_DIR/up_param/$HYOS_DEVICE/current"
(cd "$built" && sha256sum --quiet -c SHA256SUMS) || fail "$built does not match its SHA256SUMS."
out="$HYOS_OUTPUT_DIR/vendor"
install -D -m 0755 -- "$built/vendor/bin/hyos_up_param" "$out/bin/hyos_up_param"
install -D -m 0644 -- "$built/vendor/etc/hyos990/splash/logo.jpg" "$out/etc/hyos990/splash/logo.jpg"
install -m 0644 -- "$built/ORIGIN.txt" "$out/etc/hyos990/splash/ORIGIN.txt"
printf -- '- Splash: %s logo.jpg and hyos_up_param installed.\n' "$(sed -n 's/^panel=//p' "$built/ORIGIN.txt")" >&2
