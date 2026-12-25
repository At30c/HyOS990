#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the Samsung face HAL of blobs/y2s (the stock G986BXXSNHYB1 service, its engine, the vendor
# camera NDK and the HIDL interface libraries the LineageOS vendor lacks, all in the vendor) and builds
# the HyOS990 secure camera provider against this port (scripts/seccam_build.sh,
# modules/exynos990/seccam), which hyos_micam_service loads at start.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
port=${HYOS_PORT_DIR%/fs}
blobs=$(bash "$ROOT/scripts/blobs.sh" path y2s 2>/dev/null) || fail 'blobs of y2s not fetched (scripts/blobs.sh fetch y2s).'
out="$HYOS_OUTPUT_DIR/vendor"
mkdir -p "$out/bin/hw" "$out/lib64" "$out/etc/hyos_face"
install -m 0755 -- "$blobs/vendor/bin/hw/vendor.samsung.hardware.biometrics.face@2.0-service" "$out/bin/hw/"
for lib in "$blobs"/vendor/lib64/*.so "$blobs"/system/system/lib64/*.so; do
    [[ ! -e $port/fs/vendor/lib64/${lib##*/} ]] || fail "vendor/lib64/${lib##*/} already exists in the vendor."
    install -m 0644 -- "$lib" "$out/lib64/"
done
install -m 0644 -- "$blobs/device-blob.conf" "$out/etc/hyos_face/y2s-blob.conf"
bash "$ROOT/scripts/seccam_build.sh" "$HYOS_DEVICE" --port-dir "$port" >&2
seccam="$HYOS_OUT_DIR/seccam/$HYOS_DEVICE/current"
install -m 0644 -- "$seccam/vendor/lib64/libhyos_secure_camera.so" "$out/lib64/"
for f in ORIGIN.txt NOTICE; do
    [[ ! -f $seccam/$f ]] || install -m 0644 -- "$seccam/$f" "$out/etc/hyos_face/seccam-$f"
done
printf -- '- Face unlock: Samsung face HAL (%s) and the secure camera provider installed.\n' \
    "$(sed -n 's/^VERSION=//p' "$blobs/device-blob.conf")" >&2
