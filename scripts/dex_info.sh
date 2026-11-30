#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: versions and class count of the dex files of an APK/JAR (or of a loose .dex),
# reading the headers. Handles the DEX 041 format (Android 15+), in which a classesN.dex
# may be a container with several dex files in sequence: each inner dex is counted.
# Used to check decompilation and recompilation (apktool/smali) without losing classes.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

help() {
    cat <<'EOF'
Usage: scripts/dex_info.sh FILE.apk|FILE.jar|FILE.dex [--classes]

Lists, for each classesN.dex entry, the format version, how many dex files the container
holds and how many classes each one defines. With --classes, prints only the class total.
EOF
}

[[ ${1:-} && ${1:-} != -h && ${1:-} != --help ]] || { help; [[ -n ${1:-} ]]; exit; }
file=$1 only_total=false
[[ ${2:-} == --classes ]] && only_total=true
[[ -f $file ]] || fail "File not found: $file"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/hyos-dex.XXXXXX")
trap 'rm -rf -- "$tmp"' EXIT

u32() { od -An -tu4 -j"$2" -N4 -- "$1" | tr -d ' '; }

# dex_scan DEX_FILE -> "version inner_dex classes"; fails on an invalid header.
dex_scan() {
    local f=$1 total off=0 n=0 classes=0 size ver magic
    total=$(stat -c %s -- "$f")
    ver=$(head -c 7 -- "$f" | tail -c 3)
    while (( off < total )); do
        magic=$(od -An -c -j"$off" -N4 -- "$f" | tr -d ' ')
        [[ $magic == 'dex\n' ]] || fail "Invalid dex header in $(basename "$f") (offset $off)."
        size=$(u32 "$f" $((off + 32)))           # file_size of the inner dex
        (( size > 0 && off + size <= total )) || fail "Invalid dex size in $(basename "$f")."
        classes=$((classes + $(u32 "$f" $((off + 96)))))   # class_defs_size
        n=$((n + 1)) off=$((off + size))
    done
    printf '%s %s %s\n' "$ver" "$n" "$classes"
}

sum=0
if [[ $file == *.dex ]]; then
    read -r ver n c < <(dex_scan "$file")
    $only_total || printf '%s: DEX %s, %s dex, %s classes\n' "$(basename "$file")" "$ver" "$n" "$c"
    sum=$c
else
    mapfile -t entries < <(unzip -Z1 "$file" | grep -E '^classes[0-9]*\.dex$' | sort -V)
    (( ${#entries[@]} )) || fail "No classesN.dex in $file."
    for e in "${entries[@]}"; do
        unzip -p "$file" "$e" > "$tmp/x.dex"
        read -r ver n c < <(dex_scan "$tmp/x.dex")
        $only_total || printf '%s: DEX %s, %s dex, %s classes\n' "$e" "$ver" "$n" "$c"
        sum=$((sum + c))
    done
fi
if $only_total; then printf '%s\n' "$sum"; else printf 'Total: %s classes\n' "$sum"; fi
