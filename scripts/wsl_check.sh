#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: environment check for the builder under Windows (WSL2 Ubuntu, chosen by the owner on
# 06/12/2026; guide in docs/windows-wsl2.md). Outside WSL it only says so and exits 0.
# Errors (exit 1) are what breaks the build:
#   - WSL1 (no real Linux kernel: no FUSE, no loop devices);
#   - the repository or out/ on a Windows drive (/mnt/c...: 9p/drvfs, slow, no Unix modes or
#     symlinks the images need);
#   - shell scripts with CRLF line endings (a Windows checkout).
# Warnings: WSL memory below what the heavy stages want (.wslconfig), no /dev/fuse, little free space
# in out/, missing release keys, missing sibling repositories, no USB device (usbipd-win).
# Usage: bash scripts/wsl_check.sh [--quiet]   (--quiet: print only the errors and warnings)
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
quiet=false
[[ ${1:-} != --quiet ]] || quiet=true
out=${HYOS_OUT_DIR:-"$root/out"}
errors=0 warnings=0
ok() { [[ $quiet == true ]] || printf 'OK: %s\n' "$*"; }
warn() { printf 'Warning: %s\n' "$*" >&2; warnings=$((warnings + 1)); }
err() { printf 'Error: %s\n' "$*" >&2; errors=$((errors + 1)); }

release=$(cat /proc/sys/kernel/osrelease 2>/dev/null || true)
if [[ $release != *[Mm]icrosoft* && -z ${WSL_DISTRO_NAME:-} ]]; then
    [[ $quiet == true ]] || echo "Not running under WSL (kernel $release): nothing to check."
    exit 0
fi
# WSL1 reports "...-Microsoft"; WSL2 "...-microsoft-standard-WSL2".
if [[ $release == *-Microsoft ]]; then
    err "WSL1 ($release): convert the distribution with: wsl --set-version ${WSL_DISTRO_NAME:-Ubuntu} 2"
else
    ok "WSL2 ($release, distribution ${WSL_DISTRO_NAME:-?})"
fi

fs_type() { stat -f -c %T -- "$1" 2>/dev/null || echo unknown; }
for dir in "$root" "$out"; do
    [[ -e $dir ]] || continue
    real=$(readlink -f -- "$dir")
    type=$(fs_type "$real")
    case $real in
        /mnt/[a-z]|/mnt/[a-z]/*) err "$dir is on a Windows drive ($real, $type): keep the repository and out/ in the WSL filesystem (for example ~/Git/HyOS990) or on a disk mounted with wsl --mount." ;;
        *) case $type in
               v9fs|9p|fuseblk|drvfs) err "$dir is on $type ($real): use an ext4 filesystem." ;;
               *) ok "$dir on $type" ;;
           esac ;;
    esac
done

crlf=$(grep -rlI $'\r$' --include='*.sh' --include='*.pl' --include='*.conf' --include='*.txt' \
    -- "$root/build.sh" "$root/scripts" "$root/port" "$root/platforms" "$root/devices" "$root/blobs" 2>/dev/null | head -5 || true)
if [[ -n $crlf ]]; then
    err "files with CRLF line endings (a Windows checkout); clone inside WSL, or run git config core.autocrlf false and check out again:"
    printf '  %s\n' $crlf >&2
else
    ok 'no CRLF line endings'
fi
[[ $(git -C "$root" config --get core.autocrlf 2>/dev/null || true) != true ]] ||
    warn 'git core.autocrlf=true in this repository: set it to false (git config core.autocrlf false).'

mem_kb=$(awk '/^MemTotal:/ {print $2}' /proc/meminfo)
swap_kb=$(awk '/^SwapTotal:/ {print $2}' /proc/meminfo)
if (( mem_kb < 7 * 1024 * 1024 )); then
    warn "WSL has $((mem_kb / 1024)) MiB of RAM and $((swap_kb / 1024)) MiB of swap; give it more in %UserProfile%\\.wslconfig ([wsl2] memory=8GB, swap=16GB) and run wsl --shutdown."
else
    ok "memory $((mem_kb / 1024)) MiB, swap $((swap_kb / 1024)) MiB"
fi

if [[ -c /dev/fuse ]]; then ok '/dev/fuse present (fuse2fs/erofsfuse for the extraction)'
else warn '/dev/fuse missing: the full extraction (level 3) needs FUSE; scripts/blobs.sh --local does not.'; fi

if [[ -d $out ]]; then
    free_gb=$(( $(df -Pk -- "$out" | awk 'NR == 2 {print $4}') / 1024 / 1024 ))
    if (( free_gb < 60 )); then warn "only $free_gb GiB free in $out (a full build wants about 60 GiB)."
    else ok "$free_gb GiB free in $out"; fi
else
    warn "$out does not exist yet (it is created by the first stage)."
fi

keys=${HYOS_KEYS_DIR:-"$HOME/.hyos990-keys"}
if [[ -f $keys/releasekey.pk8 && -f $keys/platform.pk8 && -f $keys/avb.pem ]]; then
    [[ $(stat -c %a -- "$keys") == 700 ]] || warn "$keys should be mode 700 (chmod 700; files 600)."
    ok "release keys in $keys"
else
    warn "release keys missing in $keys: copy them from the old machine (scripts/release_keys.sh); without them builds are signed with the public test keys and devices on the release keys refuse the OTA."
fi

for sibling in ShitStockModOrSomething; do
    [[ -d $root/../$sibling ]] && ok "../$sibling present" || warn "../$sibling missing (HYOS_UN1CA_DIR, local android-tools source; the network is used instead)."
done

if command -v adb > /dev/null; then
    if adb devices 2>/dev/null | awk 'NR > 1 && $2 == "device"' | grep -q .; then ok 'adb sees a device'
    else warn 'adb sees no device: attach the phone to WSL with usbipd-win (docs/windows-wsl2.md, USB).'; fi
fi
command -v heimdall > /dev/null || warn 'heimdall missing (flashing): scripts/dependencies.sh, or flash from Windows (docs/windows-wsl2.md).'

if (( errors )); then
    printf '%d error(s), %d warning(s). See docs/windows-wsl2.md.\n' "$errors" "$warnings" >&2
    exit 1
fi
[[ $quiet == true && $warnings == 0 ]] || printf 'WSL check: %d warning(s).\n' "$warnings" >&2
