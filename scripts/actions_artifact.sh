#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: downloads the artifact of a GitHub Actions build of this repository, unpacks it and checks
# the packages against the SHA256SUMS the build puts in it.
#
#   bash scripts/actions_artifact.sh [RUN_ID] [--workflow FILE] [--dest DIR] [--keep-zip]
#
# RUN_ID: default the newest successful run of the workflow (build.yml) on the current branch.
# DEST: default <Windows folder>/builds/<artifact name> under WSL (scripts/windows_share.sh), else
# out/actions/<artifact name>. A DEST already holding the same artifact is left as it is.
#
# The download goes through aria2c with 16 connections on the artifact's signed URL: on 25/12/2026 one
# connection gave ~0.4 MB/s for the 11.9 GB 0.4.4 artifact, 16 gave ~32 MB/s. A signed URL expires, so
# a stopped download resumes with a new one. On a Windows drive the zip is unpacked by the Windows
# tar.exe and hashed by certutil.exe (native NTFS access instead of WSL2's 9P).
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/windows_share.sh"

usage() { sed -n '2,17p' "$0" | sed 's/^# \{0,1\}//'; }
fail() { echo "Error: $*" >&2; exit 1; }

run='' workflow=build.yml dest='' keep_zip=false
while (( $# )); do
    case $1 in
        --workflow) workflow=${2:?--workflow needs a file}; shift 2 ;;
        --dest) dest=${2:?--dest needs a directory}; shift 2 ;;
        --keep-zip) keep_zip=true; shift ;;
        -h|--help) usage; exit 0 ;;
        -*) fail "unknown option $1" ;;
        *) [[ -z $run && $1 =~ ^[0-9]+$ ]] || fail "unexpected argument $1"; run=$1; shift ;;
    esac
done

hyos_check_dependencies actions-artifact
repo=${HYOS_ACTIONS_REPO:-$(git -C "$root" remote get-url origin 2> /dev/null |
    sed -nE 's#^(https://github\.com/|git@github\.com:)([^/]+/[^/.]+)(\.git)?$#\2#p')}
[[ -n $repo ]] || fail 'GitHub repository unknown: set HYOS_ACTIONS_REPO=owner/name.'

if [[ -z $run ]]; then
    branch=$(git -C "$root" rev-parse --abbrev-ref HEAD)
    run=$(gh run list -R "$repo" --workflow "$workflow" --branch "$branch" --status success --limit 1 \
        --json databaseId --jq '.[0].databaseId // empty')
    [[ -n $run ]] || fail "no successful $workflow run on $branch."
fi
mapfile -t artifacts < <(gh api "repos/$repo/actions/runs/$run/artifacts" \
    --jq '.artifacts[] | select(.expired == false) | "\(.id) \(.size_in_bytes) \(.name)"')
(( ${#artifacts[@]} )) || fail "run $run has no artifact left (they expire after a few days)."

for entry in "${artifacts[@]}"; do
    read -r id size name <<< "$entry"
    [[ $name =~ ^[A-Za-z0-9._-]+$ ]] || fail "unexpected artifact name: $name"
    target=$dest
    if [[ -z $target ]]; then
        if hyos_windows_in_wsl && [[ ${HYOS_WINDOWS_DIR:-} != none ]] && share=$(hyos_windows_dir); then
            target="$share/builds/$name"
        else
            target="$HYOS_OUT_DIR/actions/$name"
        fi
    fi
    mkdir -p -- "$target"
    if [[ -f $target/.artifact && $(cat -- "$target/.artifact") == "$id" ]]; then
        echo "- $name (run $run): already in $target" >&2
        continue
    fi
    echo "- $name (run $run, $(( size / 1048576 )) MiB) into $target" >&2
    zip="$target/.artifact.zip"
    for try in 1 2 3 4 5 6; do
        # The API answers with a redirect to a signed URL; aria2c gets that URL, not the token.
        url=$(curl -sS -D - -o /dev/null -H "Authorization: Bearer $(gh auth token)" \
            "https://api.github.com/repos/$repo/actions/artifacts/$id/zip" | tr -d '\r' |
            awk 'tolower($1) == "location:" { print $2 }')
        if [[ -z $url ]]; then echo "  try $try: no download URL" >&2; sleep 10; continue; fi
        # A zip left complete by an earlier run (unpacking failed, say) is not downloaded again.
        length=$(curl -sS -I "$url" | tr -d '\r' | awk 'tolower($1) == "content-length:" { print $2 }')
        if [[ -f $zip && ! -f $zip.aria2 && -n $length && $(stat -c %s -- "$zip") == "$length" ]]; then
            echo '  zip already downloaded' >&2
            break
        fi
        if aria2c -q -c -x 16 -s 16 -k 32M --file-allocation=none --max-tries=3 --retry-wait=5 \
            -d "${zip%/*}" -o "${zip##*/}" "$url"; then
            break
        fi
        echo "  try $try: download stopped, resuming with a new URL" >&2
    done
    [[ -f $zip && ! -f $zip.aria2 ]] || fail "download of $name incomplete (run the command again to resume)."
    echo '  unpacking...' >&2
    hyos_windows_extract "$zip" "$target"
    if [[ -f $target/SHA256SUMS ]]; then
        echo '  checking SHA256SUMS...' >&2
        hyos_windows_check "$target" || fail "$name: the files do not match SHA256SUMS."
    else
        echo "  Warning: $name has no SHA256SUMS; the files were not checked." >&2
    fi
    $keep_zip || rm -f -- "$zip"
    printf '%s\n' "$id" > "$target/.artifact"
    printf '%s\n' "$target"
done
