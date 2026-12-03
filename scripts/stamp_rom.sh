#!/usr/bin/env bash
# HyOS990: stamps the ROM into the port's system, called by the images stage on every build.
#
# Model: scripts/internal/stamp_build_info.sh from ShitStockMod (UN1CA, Salvo Giangreco,
# GPL-3.0-or-later; fork At30c/ShitStockModOrSomething), which renews ro.unica.timestamp on
# every build so incremental OTAs are not rejected as "build is not newer".
# Differences: HyOS990 is not a git repository (no commit) and the timestamp only changes when
# the ROM content changes (decided by images.sh), not on every run.
#
# Usage: scripts/stamp_rom.sh --port DIR --device DEVICE --timestamp SECONDS
# Writes to <port>/fs/system/system:
#   build.prop                 ro.hyos.version, ro.hyos.codename (if any), ro.hyos.timestamp and
#                              ro.hyos.ota.manifest (if any; {device} becomes the device)
#   etc/hyos_build_info.txt    version, device, model and date, for error reports
# The prop contexts, fs_config and file_context of the file come from the
# port/system/ROM identification module.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
port='' device='' timestamp=''
while [[ $# -gt 0 ]]; do
    case $1 in
        --port) port=${2:-} ;;
        --device) device=${2:-} ;;
        --timestamp) timestamp=${2:-} ;;
        *) fail "Unknown option: $1" ;;
    esac
    shift 2 || fail "Provide a value for $1."
done
[[ -d $port && -n $device && $timestamp =~ ^[0-9]+$ ]] || \
    fail 'Usage: scripts/stamp_rom.sh --port DIR --device DEVICE --timestamp SECONDS'
conf=${HYOS_VERSION_CONF:-"$ROOT/configs/version.conf"}
[[ -f $conf ]] || fail "configs/version.conf missing."
version=$(sed -n 's/^VERSION=//p' "$conf" | tail -1)
codename=$(sed -n 's/^CODENAME=//p' "$conf" | tail -1)
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || fail "Invalid VERSION in configs/version.conf: '$version' (use MAJOR.MINOR.PATCH)."
[[ $codename =~ ^[A-Za-z0-9._-]*$ ]] || fail "Invalid CODENAME in configs/version.conf: '$codename'."
manifest=$(sed -n 's/^OTA_MANIFEST=//p' "$conf" | tail -1)
manifest=${manifest//\{device\}/$device}
url_ok='^https://[^[:space:]"\\]+$'
[[ -z $manifest || $manifest =~ $url_ok ]] || \
    fail "Invalid OTA_MANIFEST in configs/version.conf: '$manifest' (use an https:// URL)."

system="$port/fs/system/system"
prop="$system/build.prop"
info="$system/etc/hyos_build_info.txt"
[[ -f $prop ]] || fail "system build.prop missing: $prop"
[[ -f $info ]] || fail "hyos_build_info.txt missing (system/ROM identification module not applied?)."
dev_prop=$(sed -n 's/^ro\.hyos\.device=//p' "$prop")
model=$(sed -n 's/^ro\.hyos\.model=//p' "$prop")
maintainer=$(sed -n 's/^ro\.hyos\.maintainer=//p' "$prop")
[[ $dev_prop == "$device" ]] || \
    fail "ro.hyos.device ($dev_prop) does not match $device (system/ROM identification module applied?)."

# Rewrites only the stamped props, right after ro.hyos.model, without duplicates.
tmp=$(mktemp)
awk -v version="$version" -v codename="$codename" -v ts="$timestamp" -v manifest="$manifest" '
    /^ro\.hyos\.(version|codename|timestamp|ota\.manifest)=/ { next }
    { print }
    /^ro\.hyos\.model=/ {
        print "ro.hyos.version=" version
        if (codename != "") print "ro.hyos.codename=" codename
        print "ro.hyos.timestamp=" ts
        if (manifest != "") print "ro.hyos.ota.manifest=" manifest
    }
' "$prop" > "$tmp"
grep -qx "ro.hyos.timestamp=$timestamp" "$tmp" || { rm -f "$tmp"; fail 'ro.hyos.model missing from build.prop.'; }
cat "$tmp" > "$prop"
rm -f "$tmp"

{
    printf 'version=%s\n' "$version"
    [[ -z $codename ]] || printf 'codename=%s\n' "$codename"
    printf 'device=%s\n' "$dev_prop"
    printf 'model=%s\n' "$model"
    [[ -z $maintainer ]] || printf 'maintainer=%s\n' "$maintainer"
    printf 'timestamp=%s\n' "$timestamp"
    printf 'build_date=%s\n' "$(date -u -d "@$timestamp" --iso-8601=seconds)"
} > "$info"
printf '%s\n' "- ROM $version${codename:+ ($codename)} for $dev_prop ($model), timestamp $timestamp" >&2
