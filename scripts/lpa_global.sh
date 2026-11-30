#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: prepares the Xiaomi eSIM LPA (MIUIEsimLPA, package com.miui.euicc) from the nezha
# global ROM, for the port/product/Xiaomi eSIM LPA module.
#
# The CN ROM (port base) does not ship the LPA. The global one ships it in
# mi_ext/product/priv-app/MIUIEsimLPA, signed with the same platform certificate as the CN ROM
# (analysis in docs/ims-esim.md, global ROM LPA). This script extracts only the mi_ext partition
# from the global Fastboot package, without the full extraction (13 GB): package super.img ->
# simg2img (if sparse) -> lpunpack -p mi_ext -> fsck.erofs, and keeps the APK, the global
# permission list, the SHA-256 sums and the origin in out/extract/lpa-global/<version>/.
# Intermediate files are deleted at the end.
#
# Usage: scripts/lpa_global.sh prepare [--package FILE.tgz]
#        scripts/lpa_global.sh check
# Default package: the newest .tgz in out/downloads/hyperos/nezha_global/, downloaded with
#   scripts/downloader.sh hyperos download --device nezha_global --region MIXM --method Fastboot
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
source "$ROOT/scripts/dependencies.sh"

action=${1:-}; shift || true
case $action in prepare|check) ;; *) sed -n '13,16p' "$0" >&2; exit 1 ;; esac
hyos_check_dependencies lpa-global "$action"

package=''
while [[ $# -gt 0 ]]; do
    # --pacote: old Portuguese name, still accepted.
    case $1 in --package|--pacote) package=${2:-} ;; *) fail "unknown option: $1" ;; esac
    shift 2 || fail "missing value for $1"
done
dest_base="$HYOS_OUT_DIR/extract/lpa-global"
work=''

check() {
    local d
    d=$(ls -d "$dest_base"/*/ 2>/dev/null | sort | tail -1)
    [[ -n $d && -f $d/SHA256SUMS ]] || fail "Global LPA not prepared (run scripts/lpa_global.sh prepare)."
    (cd "$d" && sha256sum -c --quiet SHA256SUMS) || fail "hashes do not match in $d"
    printf '%s\n' "${d%/}"
}

prepare() {
    if [[ -z $package ]]; then
        package=$(ls -t "$HYOS_OUT_DIR"/downloads/hyperos/nezha_global/*.tgz 2>/dev/null | head -1 || true)
    fi
    [[ -f $package ]] || fail 'global Fastboot package missing (see the usage in scripts/lpa_global.sh).'
    local version raw d
    version=$(sed -n 's/.*_\(OS[0-9.]*\.[A-Z]*\)_.*/\1/p' <<< "${package##*/}")
    [[ $version =~ ^OS[0-9.]+[A-Z]+$ ]] || fail "version not recognized in the name: ${package##*/}"
    d="$dest_base/$version"
    [[ ! -e $d ]] || fail "$d already exists (delete it to redo)."
    work=$(mktemp -d "$HYOS_OUT_DIR/.lpa-global.XXXXXX")
    trap '[[ -z $work ]] || rm -rf -- "$work"' EXIT

    printf -- '- Extracting super.img from %s...\n' "${package##*/}" >&2
    tar -xzf "$package" -C "$work" --no-same-owner --wildcards '*/images/super.img*' ||
        fail 'super.img missing from the package.'
    local super
    super=$(find "$work" -path '*/images/super.img' -type f | head -1)
    [[ -f $super ]] || fail 'super.img not found (packages split into parts are not supported).'
    raw=$super
    if [[ $(od -An -tx1 -N4 -- "$super" | tr -d ' \n') == 3aff26ed ]]; then
        printf -- '- Converting the sparse super...\n' >&2
        raw="$work/super.raw.img"
        simg2img "$super" "$raw"
        rm -f -- "$super"
    fi
    mkdir -p "$work/part"
    # A/B super (nezha is A/B): the partition comes as mi_ext_a.
    local name
    for name in mi_ext_a mi_ext; do
        lpunpack -p "$name" "$raw" "$work/part" >/dev/null 2>&1 && break
    done
    rm -f -- "$raw"
    [[ -f $work/part/$name.img ]] || fail 'mi_ext missing from the super.'
    fsck.erofs --extract="$work/mi_ext" --no-preserve "$work/part/$name.img" >/dev/null ||
        fail 'mi_ext is not a readable EROFS.'

    local app="$work/mi_ext/product/priv-app/MIUIEsimLPA" perm="$work/mi_ext/product/etc/permissions/privapp-permissions-miext.xml"
    [[ -f $app/MIUIEsimLPA.apk ]] || fail 'MIUIEsimLPA.apk missing from mi_ext.'
    [[ -f $perm ]] || fail 'privapp-permissions-miext.xml missing from mi_ext.'
    grep -q 'package="com.miui.euicc"' "$perm" || fail 'the global list does not have com.miui.euicc.'
    mkdir -p "$d"
    cp -- "$app/MIUIEsimLPA.apk" "$d/"
    cp -- "$perm" "$d/privapp-permissions-miext.xml"
    {
        printf 'Origin: %s\n' "${package##*/}"
        printf 'Package SHA-256: %s\n' "$(sha256sum -- "$package" | cut -c1-64)"
        printf 'Paths: mi_ext/product/priv-app/MIUIEsimLPA/MIUIEsimLPA.apk and\n'
        printf '       mi_ext/product/etc/permissions/privapp-permissions-miext.xml\n'
        printf 'Author: Xiaomi (proprietary; redistributed only inside the user ROM)\n'
        printf 'Prepared on: %s\n' "$(date -u --iso-8601=seconds)"
    } > "$d/ORIGIN.txt"
    (cd "$d" && sha256sum MIUIEsimLPA.apk privapp-permissions-miext.xml > SHA256SUMS)
    printf -- '- Global LPA in %s\n' "$d" >&2
    printf '%s\n' "$d"
}

"$action"
