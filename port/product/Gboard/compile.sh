#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: Gboard (com.google.android.inputmethod.latin) as the system keyboard. The CN base ships
# only the Xiaomi CN keyboards (removed by remove.txt); the nezha global ROM ships Gboard in
# product/app/LatinImeGoogle, a normal (not privileged) app signed by Google. It is taken from that
# ROM through blobs/nezha_global (BLOBS=, fetched before this runs, every SHA-256 checked) and installed
# unchanged (SIGN=false), so the Play Store updates it. HyOS990 project code; the APK is Google's.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
blobs=$(bash "$ROOT/scripts/blobs.sh" path nezha_global) || fail 'blobs of nezha_global not fetched.'
apk="$blobs/product/app/LatinImeGoogle/LatinImeGoogle.apk"
[[ -f $apk ]] || fail "Gboard missing from the nezha_global blobs: $apk"
[[ ! -e $HYOS_PARTITION_DIR/app/LatinImeGoogle ]] || fail 'product/app/LatinImeGoogle already exists.'
dest="$HYOS_OUTPUT_DIR/product/app/LatinImeGoogle"
mkdir -p -- "$dest"
install -m 0644 -- "$apk" "$dest/LatinImeGoogle.apk"
printf -- '- Gboard: %s (%s) from the nezha global ROM.\n' "${apk##*/}" "$(du -h "$apk" | cut -f1)" >&2
