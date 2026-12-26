#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: the Windows folder (NTFS) for what the owner uses from Windows: packages, Actions
# artifacts. The builder's own work stays on the WSL ext4 out/, where it is fast (owner's choice,
# 26/12/2026; docs/windows-wsl2.md, "The Windows folder"). Measured on the owner's PC: 3000 small
# files took 7.5 s on NTFS through WSL2 (9P) against 0.05 s on ext4, so only finished files go here.
#
#   bash scripts/windows_share.sh dir                      # the folder (created when missing)
#   bash scripts/windows_share.sh publish SUBDIR FILE...   # copy into <folder>/SUBDIR, SHA-256 checked
#   bash scripts/windows_share.sh extract ARCHIVE DEST     # unpack (Windows tar.exe when DEST is on NTFS)
#   bash scripts/windows_share.sh sha256 FILE              # SHA-256 (Windows certutil.exe on NTFS)
#   bash scripts/windows_share.sh check DIR                # check DIR/SHA256SUMS (natively on NTFS)
#
# Folder: HYOS_WINDOWS_DIR, a WSL path on a Windows drive (/mnt/d/HyOS990); default
# %USERPROFILE%\HyOS990. HYOS_WINDOWS_DIR=none turns the folder off. A new folder is made case
# sensitive (fsutil.exe file setCaseSensitiveInfo), which new subdirectories inherit, so files that
# differ only by case stay apart, as on Linux.
#
# Outside WSL (GitHub Actions, a Linux PC) `publish` does nothing and exits 0, so the build scripts
# can call it unconditionally; `dir` fails; `extract` and `sha256` use the Linux tools.
#
# Also a library: source it and call hyos_windows_dir, hyos_windows_publish, hyos_windows_extract and
# hyos_windows_sha256. For the tests, HYOS_WINDOWS_FAKE_WSL=1 (or 0) forces WSL on (or off) and
# HYOS_WINDOWS_MNT replaces /mnt as the root of the drive letters.
# By At30c, GPL-3.0-or-later.

hyos_windows_in_wsl() {
    case ${HYOS_WINDOWS_FAKE_WSL:-} in 1) return 0 ;; 0) return 1 ;; esac
    [[ -n ${WSL_DISTRO_NAME:-} ]] || grep -qi microsoft /proc/sys/kernel/osrelease 2> /dev/null
}

# hyos_windows_on_drive PATH: true when PATH is on a Windows drive (/mnt/<letter>/...).
hyos_windows_on_drive() {
    local mnt=${HYOS_WINDOWS_MNT:-/mnt} path
    path=$(readlink -m -- "$1")
    [[ $path =~ ^$mnt/[a-z](/|$) ]]
}

# Windows tools are run from a Windows directory (started from a WSL path, cmd.exe warns about UNC)
# and without the WSL stdin: inside a `while read` loop, certutil.exe read the rest of the list it was
# checking and the loop stopped after one file (26/12/2026).
hyos_windows_run() {
    (cd -- "${HYOS_WINDOWS_MNT:-/mnt}/c" 2> /dev/null || cd /; "$@" < /dev/null)
}

# hyos_windows_tool NAME: the Windows System32 copy of NAME (tar.exe, certutil.exe, fsutil.exe). The
# PATH is not trusted: on the owner's PC it found Git for Windows' GNU tar.exe first, which reads
# "C:\..." as a remote host (26/12/2026). HYOS_WINDOWS_SYSTEM32 replaces the folder (tests).
hyos_windows_tool() {
    local sys=${HYOS_WINDOWS_SYSTEM32:-} root
    if [[ -z $sys ]]; then
        root=$(hyos_windows_run cmd.exe /d /c 'echo %SystemRoot%' 2> /dev/null | tr -d '\r')
        [[ $root =~ ^[A-Za-z]:\\ ]] || root='C:\Windows'
        sys="$(wslpath -u "$root")/System32"
    fi
    printf '%s/%s\n' "$sys" "$1"
}

# hyos_windows_dir: prints the folder, creating it (case sensitive) when missing.
hyos_windows_dir() {
    local dir=${HYOS_WINDOWS_DIR:-} profile
    [[ $dir != none ]] || { echo 'Windows folder turned off (HYOS_WINDOWS_DIR=none).' >&2; return 1; }
    hyos_windows_in_wsl || { echo 'Not under WSL: no Windows folder.' >&2; return 1; }
    if declare -F hyos_check_dependencies > /dev/null; then hyos_check_dependencies windows-share || return 1; fi
    if [[ -z $dir ]]; then
        profile=$(hyos_windows_run cmd.exe /d /c 'echo %USERPROFILE%' 2> /dev/null | tr -d '\r')
        [[ $profile =~ ^[A-Za-z]:\\ ]] || { echo "Cannot read %USERPROFILE% through cmd.exe (got '$profile'); set HYOS_WINDOWS_DIR." >&2; return 1; }
        dir="$(wslpath -u "$profile")/HyOS990"
    fi
    hyos_windows_on_drive "$dir" || { echo "HYOS_WINDOWS_DIR must be on a Windows drive (/mnt/<letter>/...): $dir" >&2; return 1; }
    if [[ ! -d $dir ]]; then
        mkdir -p -- "$dir" || return 1
        if ! hyos_windows_run "$(hyos_windows_tool fsutil.exe)" file setCaseSensitiveInfo "$(wslpath -w "$dir")" enable > /dev/null 2>&1; then
            echo "Warning: could not make $dir case sensitive (fsutil.exe); files that differ only by case would collide there." >&2
        fi
    fi
    printf '%s\n' "$dir"
}

# hyos_windows_sha256 FILE: the SHA-256 of FILE, read natively by Windows when FILE is on NTFS (reading
# a large file through 9P is several times slower).
hyos_windows_sha256() {
    local file=$1 hash
    if hyos_windows_in_wsl && hyos_windows_on_drive "$file"; then
        hash=$(hyos_windows_run "$(hyos_windows_tool certutil.exe)" -hashfile "$(wslpath -w "$file")" SHA256 2> /dev/null |
            tr -d '\r ' | grep -m1 -E '^[0-9a-fA-F]{64}$' | tr 'A-F' 'a-f') || true
        [[ -n $hash ]] && { printf '%s\n' "$hash"; return 0; }
    fi
    sha256sum -- "$file" | cut -d' ' -f1
}

# hyos_windows_publish SUBDIR FILE...: copies the files into <folder>/SUBDIR, checks each copy by
# SHA-256 and keeps SUBDIR/SHA256SUMS up to date (one line per file name). No folder: does nothing.
hyos_windows_publish() {
    local sub=$1 dir dest file name want got sums tmp
    shift
    [[ $sub != /* && $sub != *..* ]] || { echo "publish: SUBDIR must be relative: $sub" >&2; return 1; }
    hyos_windows_in_wsl || return 0
    [[ ${HYOS_WINDOWS_DIR:-} != none ]] || return 0
    dir=$(hyos_windows_dir) || return 1
    dest="$dir/$sub"
    mkdir -p -- "$dest" || return 1
    sums="$dest/SHA256SUMS"
    for file in "$@"; do
        [[ -f $file ]] || { echo "publish: not a file: $file" >&2; return 1; }
        name=${file##*/}
        want=$(sha256sum -- "$file" | cut -d' ' -f1)
        cp -- "$file" "$dest/$name.part" && mv -f -- "$dest/$name.part" "$dest/$name" || { rm -f -- "$dest/$name.part"; return 1; }
        got=$(hyos_windows_sha256 "$dest/$name")
        [[ $got == "$want" ]] || { echo "publish: the copy of $name differs ($got, expected $want)" >&2; rm -f -- "$dest/$name"; return 1; }
        # sha256sum lines: 64 hex digits, two spaces, the name (from column 67).
        tmp=$(mktemp)
        [[ ! -f $sums ]] || awk -v n="$name" 'substr($0, 67) != n' "$sums" > "$tmp"
        printf '%s  %s\n' "$want" "$name" >> "$tmp"
        cp -- "$tmp" "$sums"; rm -f -- "$tmp"
        echo "- Windows folder: $(wslpath -w "$dest/$name" 2> /dev/null || echo "$dest/$name")" >&2
    done
}

# hyos_windows_extract ARCHIVE DEST: unpacks ARCHIVE (zip, tar, tar.gz, tar.xz, tar.zst) into DEST.
# On a Windows drive the Windows tar.exe (libarchive) does it natively; elsewhere unzip or tar.
hyos_windows_extract() {
    local archive=$1 dest=$2
    [[ -f $archive ]] || { echo "extract: no archive $archive" >&2; return 1; }
    mkdir -p -- "$dest" || return 1
    if hyos_windows_in_wsl && hyos_windows_on_drive "$dest" && hyos_windows_on_drive "$archive"; then
        hyos_windows_run "$(hyos_windows_tool tar.exe)" -xf "$(wslpath -w "$archive")" -C "$(wslpath -w "$dest")"
    elif [[ $archive == *.zip ]]; then
        unzip -q -o -- "$archive" -d "$dest"
    else
        tar -xf "$archive" -C "$dest"
    fi
}

# hyos_windows_check DIR: checks the files listed in DIR/SHA256SUMS (natively on NTFS); every listed
# file must exist and match. Prints one OK line per file to stderr.
hyos_windows_check() {
    local dir=$1 want file got n=0
    [[ -f $dir/SHA256SUMS ]] || { echo "check: no $dir/SHA256SUMS" >&2; return 1; }
    while read -r want file <&3; do
        file=${file#\*}
        [[ -n $want ]] || continue
        [[ -f $dir/$file ]] || { echo "check: $file listed in SHA256SUMS is missing" >&2; return 1; }
        got=$(hyos_windows_sha256 "$dir/$file")
        [[ $got == "$want" ]] || { echo "check: $file does not match SHA256SUMS ($got)" >&2; return 1; }
        echo "  OK $file" >&2; n=$((n + 1))
    done 3< <(tr -d '\r' < "$dir/SHA256SUMS")
    (( n > 0 )) || { echo "check: $dir/SHA256SUMS lists no file" >&2; return 1; }
}

if [[ ${BASH_SOURCE[0]} == "$0" ]]; then
    set -Eeuo pipefail
    # The dependency catalog, when the checkout has it (it declares the Windows tools as windows-share).
    _root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
    [[ ! -f $_root/scripts/dependencies.sh ]] || source "$_root/scripts/dependencies.sh"
    action=${1:-}
    shift || true
    case $action in
        dir) hyos_windows_dir ;;
        publish) (( $# >= 2 )) || { echo 'usage: windows_share.sh publish SUBDIR FILE...' >&2; exit 2; }; hyos_windows_publish "$@" ;;
        extract) (( $# == 2 )) || { echo 'usage: windows_share.sh extract ARCHIVE DEST' >&2; exit 2; }; hyos_windows_extract "$@" ;;
        sha256) (( $# == 1 )) || { echo 'usage: windows_share.sh sha256 FILE' >&2; exit 2; }; hyos_windows_sha256 "$1" ;;
        check) (( $# == 1 )) || { echo 'usage: windows_share.sh check DIR' >&2; exit 2; }; hyos_windows_check "$1" ;;
        *) sed -n '2,24p' "$0" | sed 's/^# \{0,1\}//'; [[ $action == -h || $action == --help ]] || exit 2 ;;
    esac
fi
