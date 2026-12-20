#!/usr/bin/env bash
# Copyright (c) 2025 Salvo Giangreco
# SPDX-License-Identifier: GPL-3.0-or-later
# Derived from EXTRACT_AVB_BINARIES, scripts/extract_fw.sh from UN1CA:
# https://github.com/salvogiangri/UN1CA/blob/main/scripts/extract_fw.sh
# Local reference: At30c/ShitStockModOrSomething/scripts/extract_fw.sh.
# HyOS990 adaptation: validates header/flags, keeps the source intact and writes atomically;
# uses head/tail instead of dd. Only changes byte 123 to 03, without re-signing.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
[[ $# == 2 ]] || fail 'Usage: scripts/patch_vbmeta.sh SAMSUNG_VBMETA DESTINATION'
src=$1 dest=$2
[[ -f $src && ! -L $src ]] || fail 'Samsung vbmeta missing or a symbolic link.'
[[ $src != "$dest" && ! $src -ef $dest ]] || fail 'Source and destination must be different.'
[[ $(stat -c %s -- "$src") -ge 256 ]] || fail 'Truncated vbmeta header.'
[[ $(head -c 4 -- "$src") == AVB0 ]] || fail 'AVB0 header missing.'
read -r a b c d < <(od -An -tu1 -j120 -N4 -- "$src")
[[ $a == 0 && $b == 0 && $c == 0 && $d =~ ^[0-3]$ ]] || fail 'Source flags incompatible with a one-byte change.'
# An unsigned vbmeta (no authentication block) keeps its flags: the Galaxy M21s bootloader accepts flags 0 and 1
# without a signature, and refuses flags 3 ("VBMETA: no sign info", Download mode, 20/12/2026).
read -r auth < <(od -An -v -tx1 -j12 -N8 -- "$src" | tr -d " \n"; echo)
if [[ $auth == 0000000000000000 ]]; then
    (( d < 2 )) || fail "Unsigned vbmeta with verification disabled (flags $d)."
    mkdir -p -- "$(dirname -- "$dest")"
    install -m 0644 -- "$src" "$dest"
    printf "Unsigned vbmeta copied unchanged, flags=%s.\n" "$d" >&2
    exit 0
fi
mkdir -p -- "$(dirname -- "$dest")"
tmp=$(mktemp "${dest}.XXXXXX")
trap 'rm -f -- "$tmp"' EXIT
{ head -c 123 -- "$src"; printf '\003'; tail -c +125 -- "$src"; } > "$tmp"
[[ $(stat -c %s -- "$tmp") == "$(stat -c %s -- "$src")" ]] || fail 'vbmeta size changed.'
chmod 0644 -- "$tmp"
mv -f -- "$tmp" "$dest"
printf 'Samsung vbmeta preserved, flags=3; original signature not recomputed.\n' >&2
