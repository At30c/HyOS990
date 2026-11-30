#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# update_engine (Android) verifies the payload signatures with the certificates of
# /system/etc/security/otacerts.zip. The HyperOS one only has the Xiaomi release key, so a
# payload signed by scripts/ota_payload.sh would be refused. This adds the HyOS990 OTA
# certificate (the private release key HYOS_KEYS_DIR/releasekey.x509.pem when present,
# scripts/release_keys.sh; otherwise security/aosp_testkey.x509.pem, public AOSP test key;
# HYOS_OTA_CERT overrides) as hyos990_ota.x509.pem, keeping the Xiaomi entry. The key is outside
# the module, so a key change needs the port redone from base.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
root=$(cd -- "${HYOS_MODULE_DIR:?}/../../.." && pwd)
keys=${HYOS_KEYS_DIR:-"$HOME/.hyos990-keys"}
if [[ -z ${HYOS_OTA_CERT:-} && -f $keys/releasekey.x509.pem ]]; then
    cert="$keys/releasekey.x509.pem"   # private release key (scripts/release_keys.sh)
else
    cert=${HYOS_OTA_CERT:-$root/security/aosp_testkey.x509.pem}
fi
zipf="$HYOS_PARTITION_DIR/system/etc/security/otacerts.zip"
[[ -f $cert ]] || fail "certificate missing: $cert"
[[ -f $zipf ]] || fail 'otacerts.zip missing.'
unzip -Z1 "$zipf" | grep -qx 'hyos990_ota.x509.pem' && fail 'HyOS990 OTA certificate already present (applied twice?)'
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
cp -- "$cert" "$work/hyos990_ota.x509.pem"
touch -d '2009-01-01 00:00:00' "$work/hyos990_ota.x509.pem"
( cd -- "$work" && zip -q -X -D "$zipf" hyos990_ota.x509.pem )
unzip -Z1 "$zipf" | grep -qx 'hyos990_ota.x509.pem' || fail 'certificate not added.'
