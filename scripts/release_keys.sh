#!/usr/bin/env bash
# HyOS990: private release keys, replacing the public AOSP test keys of security/ (see
# docs/beta-readiness.md). By At30c, GPL-3.0-or-later.
#
# Keys live outside the project, in HYOS_KEYS_DIR (default ~/.hyos990-keys, mode 700, files 600),
# never in a repository; without a password (user decision, 29/11/2026): protect the directory and
# keep an encrypted backup. Losing them means installed devices no longer accept OTA updates.
#
#   platform.pk8 + platform.x509.pem    APK/JAR/APEX container signing (scripts/sign_apk.sh) and the
#                                       certificate embedded in services.jar (Platform signature)
#   releasekey.pk8 + releasekey.x509.pem OTA payload signing (scripts/ota_payload.sh) and
#                                       otacerts.zip (port/system/OTA payload certificate)
#   avb.pem                             AVB footers, vbmeta and APEX payloads (scripts/avb.sh)
#
# All RSA 4096 with exponent 65537 (the AVB format requires 65537). The scripts use these files
# when present and fall back to the test keys with a warning otherwise.
#
# Usage: bash scripts/release_keys.sh generate|status
set -Eeuo pipefail
keys=${HYOS_KEYS_DIR:-"$HOME/.hyos990-keys"}
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
command -v openssl >/dev/null || fail 'openssl missing.'

new_cert_key() { # new_cert_key NAME SUBJECT: NAME.pk8 (PKCS#8 DER) + NAME.x509.pem
    local name=$1 subject=$2 tmp
    tmp=$(mktemp -d "$keys/.new.XXXXXX")
    openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -pkeyopt rsa_keygen_pubexp:65537 \
        -out "$tmp/key.pem" 2>/dev/null
    openssl req -new -x509 -sha256 -days 10000 -subj "$subject" -key "$tmp/key.pem" \
        -out "$tmp/$name.x509.pem"
    openssl pkcs8 -topk8 -nocrypt -outform DER -in "$tmp/key.pem" -out "$tmp/$name.pk8"
    chmod 600 "$tmp/$name.pk8" "$tmp/$name.x509.pem"
    mv -- "$tmp/$name.pk8" "$tmp/$name.x509.pem" "$keys/"
    rm -rf -- "$tmp"
}

status() {
    local f
    printf 'HYOS_KEYS_DIR=%s\n' "$keys"
    for f in platform.pk8 platform.x509.pem releasekey.pk8 releasekey.x509.pem avb.pem; do
        if [[ -f $keys/$f ]]; then printf '  %-20s present\n' "$f"; else printf '  %-20s missing\n' "$f"; fi
    done
    for f in platform releasekey; do
        [[ -f $keys/$f.x509.pem ]] || continue
        printf '  %s certificate SHA-256: %s\n' "$f" \
            "$(openssl x509 -in "$keys/$f.x509.pem" -outform DER | sha256sum | cut -c1-64)"
    done
}

case ${1:-} in
    generate)
        mkdir -p -- "$keys"; chmod 700 "$keys"
        for f in platform.pk8 releasekey.pk8 avb.pem; do
            [[ ! -e $keys/$f ]] || fail "$keys/$f already exists; refusing to overwrite release keys."
        done
        umask 077
        new_cert_key platform '/C=BR/O=HyOS990/OU=Release/CN=HyOS990 platform'
        new_cert_key releasekey '/C=BR/O=HyOS990/OU=Release/CN=HyOS990 OTA'
        openssl genpkey -algorithm RSA -pkeyopt rsa_keygen_bits:4096 -pkeyopt rsa_keygen_pubexp:65537 \
            -out "$keys/avb.pem.tmp" 2>/dev/null
        chmod 600 "$keys/avb.pem.tmp"; mv -- "$keys/avb.pem.tmp" "$keys/avb.pem"
        status
        printf 'Back up %s (encrypted) now: without these keys installed devices lose OTA updates.\n' "$keys"
        ;;
    status) status ;;
    *) sed -n '19p' "${BASH_SOURCE[0]}" | sed 's/^# //'; exit 2 ;;
esac
