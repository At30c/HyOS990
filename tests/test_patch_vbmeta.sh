#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the UN1CA adaptation: a single byte changed, without losing signature/data.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
mkdir -p "$ROOT/out/tmp"
work=$(mktemp -d "$ROOT/out/tmp/test-vbmeta.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
script="$ROOT/scripts/patch_vbmeta.sh"
{ printf AVB0; head -c 252 /dev/zero; printf 'Samsung signature and original descriptors'; } > "$work/stock"
hash=$(sha256sum < "$work/stock")
"$script" "$work/stock" "$work/patched"
[[ $(sha256sum < "$work/stock") == "$hash" ]]
[[ $(stat -c %s "$work/stock") == $(stat -c %s "$work/patched") ]]
[[ $(head -c 123 "$work/stock" | sha256sum) == $(head -c 123 "$work/patched" | sha256sum) ]]
[[ $(tail -c +125 "$work/stock" | sha256sum) == $(tail -c +125 "$work/patched" | sha256sum) ]]
[[ $(od -An -tu1 -j120 -N4 "$work/patched" | tr -s ' ' | sed 's/^ //') == '0 0 0 3' ]]
"$script" "$work/patched" "$work/repeated"
[[ $(sha256sum < "$work/patched") == $(sha256sum < "$work/repeated") ]]
if "$script" "$work/stock" "$work/stock"; then exit 1; fi
printf AVB0 > "$work/truncated"
if "$script" "$work/truncated" "$work/repeated"; then exit 1; fi
{ printf XXXX; tail -c +5 "$work/stock"; } > "$work/invalid"
if "$script" "$work/invalid" "$work/repeated"; then exit 1; fi
echo 'OK: vbmeta preserved, flags change isolated, reapplication and invalid inputs'
