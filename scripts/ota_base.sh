#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: rebuilds the base of an incremental A/B OTA (out/ota/base/<version>/, the layout of
# scripts/ota_publish.sh save-base) from the full A/B OTA of that version published in the OTA
# repository, for a build machine that keeps no bases: the GitHub runner, where every build runs
# since 25/12/2026. By At30c, GPL-3.0-or-later.
#
# The manifest (OTA_MANIFEST of configs/version.conf, {device} replaced) lists each published build
# with its full package split into parts; a relative part is fetched from the release of that version
# (tag = version) when the manifest is on GitHub releases, otherwise next to the manifest. The parts
# are joined, size and MD5 checked against the manifest, and scripts/payload_extract.pl writes the
# dynamic partitions, each checked against the SHA-256 of the payload manifest: they are the images a
# device runs after installing that build (full OTA, an incremental, or the recovery ZIP, all made
# from the same images). base.txt takes version= and timestamp= from the extracted system.img
# (hyos_build_info.txt), which must match the manifest entry. No compression file: published images
# always use the default EROFS compression (scripts/ota_payload.sh refuses --fast images), and the
# compression level is not recorded in an image, so scripts/ota_payload.sh skips that check.
#
# Usage: bash scripts/ota_base.sh DEVICE [--version VERSION|latest] [--output DIR]
#   latest (default): the newest build in the device's manifest. DIR defaults to
#   out/ota/base/<version>; an existing base whose SHA256SUMS still match is kept. Prints DIR.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

device=${1:-}; [[ -n $device && $device != -* ]] || fail 'usage: scripts/ota_base.sh DEVICE [--version VERSION|latest] [--output DIR]'
shift
want=latest dest=''
while (($#)); do
    case $1 in
        --version) want=${2:?}; shift 2 ;;
        --output) dest=${2:?}; shift 2 ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_check_dependencies ota-base

pattern=$(sed -n 's/^OTA_MANIFEST=//p' "$ROOT/configs/version.conf" | tail -1)
[[ -n $pattern ]] || fail 'OTA_MANIFEST is empty in configs/version.conf.'
manifest_url=${pattern//\{device\}/$device}
manifest=$(curl -fsSL --retry 5 -- "$manifest_url") || fail "manifest not downloaded: $manifest_url"
jq -e --arg d "$device" '.device == $d and (.builds | type == "array")' <<< "$manifest" > /dev/null ||
    fail "$manifest_url is not the manifest of $device."
if [[ $want == latest ]]; then
    entry=$(jq -c '.builds | max_by(.timestamp)' <<< "$manifest")
else
    entry=$(jq -c --arg v "$want" '[.builds[] | select(.version == $v)] | first' <<< "$manifest")
fi
[[ -n $entry && $entry != null ]] || fail "version $want not in $manifest_url."
version=$(jq -r .version <<< "$entry"); timestamp=$(jq -r .timestamp <<< "$entry")
size=$(jq -r .size <<< "$entry"); md5=$(jq -r .md5 <<< "$entry"); filename=$(jq -r .filename <<< "$entry")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $timestamp =~ ^[0-9]+$ && $size =~ ^[0-9]+$ && $md5 =~ ^[0-9a-f]{32}$ ]] ||
    fail "invalid manifest entry: $entry"
[[ $filename =~ ^[A-Za-z0-9._+-]+$ ]] || fail "unexpected file name: $filename"

dest=${dest:-"$HYOS_OUT_DIR/ota/base/$version"}
if [[ -f $dest/base.txt && -f $dest/SHA256SUMS ]] && (cd -- "$dest" && sha256sum --quiet -c SHA256SUMS) 2>/dev/null; then
    [[ $(sed -n 's/^version=//p' "$dest/base.txt") == "$version" ]] || fail "$dest holds another version."
    echo "- Base $version already in place: $dest" >&2
    printf '%s\n' "$dest"; exit 0
fi
[[ ! -e $dest ]] || fail "$dest exists but is not a complete base (remove it first)."

# Where relative parts live: the release of that version on GitHub, otherwise next to the manifest.
if [[ $manifest_url =~ ^(https://github\.com/[^/]+/[^/]+)/releases/ ]]; then
    part_base="${BASH_REMATCH[1]}/releases/download/$version/"
else
    part_base="${manifest_url%/*}/"
fi
work=$(mktemp -d "$HYOS_OUT_DIR/ota/.base.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
zip="$work/$filename"
mapfile -t parts < <(jq -r '.parts // [] | .[] | .url' <<< "$entry")
(( ${#parts[@]} )) || parts=("$(jq -r '.url // .filename' <<< "$entry")")
echo "- Downloading the published $version ($filename, ${#parts[@]} parts, $size bytes)..." >&2
: > "$zip"
for p in "${parts[@]}"; do
    [[ $p == http*://* ]] || p="$part_base$p"
    curl -fL --retry 5 --retry-delay 10 -o "$work/part" -- "$p" || fail "download failed: $p"
    cat -- "$work/part" >> "$zip"; rm -f -- "$work/part"
done
[[ $(stat -c %s -- "$zip") == "$size" ]] || fail "$filename: size $(stat -c %s -- "$zip"), the manifest says $size."
[[ $(md5sum -- "$zip" | cut -d' ' -f1) == "$md5" ]] || fail "$filename: MD5 differs from the manifest."

mkdir -p -- "$work/base"
mapfile -t names < <(perl "$ROOT/scripts/payload_extract.pl" list "$zip" | awk -F'\t' '$3 == "dynamic" {print $1}')
(( ${#names[@]} )) || fail "$filename: no dynamic partition in its payload."
echo "- Extracting ${names[*]}..." >&2
perl "$ROOT/scripts/payload_extract.pl" extract "$zip" "$work/base" "${names[@]}" >&2 || fail 'payload extraction failed.'
rm -f -- "$zip"

info=$(dump.erofs --cat --path=/system/etc/hyos_build_info.txt "$work/base/system.img" 2>/dev/null) ||
    fail 'hyos_build_info.txt not readable in the base system.img.'
[[ $(sed -n 's/^version=//p' <<< "$info") == "$version" && $(sed -n 's/^timestamp=//p' <<< "$info") == "$timestamp" ]] ||
    fail "the base system.img is not $version ($timestamp): $(tr '\n' ' ' <<< "$info")"
printf 'version=%s\ntimestamp=%s\ndevice=%s\nsource=%s\n' "$version" "$timestamp" "$device" "$manifest_url" > "$work/base/base.txt"
(cd -- "$work/base" && sha256sum -- *.img > SHA256SUMS)
mkdir -p -- "${dest%/*}"
mv -- "$work/base" "$dest"
echo "- Base $version: $dest" >&2
cat -- "$dest/SHA256SUMS" >&2
printf '%s\n' "$dest"
