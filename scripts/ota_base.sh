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
# --zip FILE (29/12/2026): the base from a full A/B OTA ZIP already on this machine instead of the
# published one, for a local build whose base was never published (an Actions artifact build the
# device runs, fetched with scripts/actions_artifact.sh). There is no manifest entry: the version and
# timestamp come from the extracted system.img alone (with --version, the version must match), every
# image is still checked against the payload SHA-256, and source= in base.txt names the ZIP.
# Not for release publishing: such a base is a build outside the published chain, so its incrementals
# serve only the devices that run that very build (the developer's phone). base.txt gets release=no,
# scripts/ota_payload.sh carries it into ota_info_from_<base>.txt (base_release=no) and
# scripts/ota_publish.sh leaves those incrementals out of a release; the end of the run says so.
#
# Usage: bash scripts/ota_base.sh DEVICE [--version VERSION|latest] [--zip FILE] [--output DIR]
#   latest (default): the newest build in the device's manifest. DIR defaults to
#   out/ota/base/<version>; an existing base whose SHA256SUMS still match is kept. Prints DIR.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

device=${1:-}; [[ -n $device && $device != -* ]] || fail 'usage: scripts/ota_base.sh DEVICE [--version VERSION|latest] [--zip FILE] [--output DIR]'
shift
want=latest dest='' local_zip=''
while (($#)); do
    case $1 in
        --version) want=${2:?}; shift 2 ;;
        --zip) local_zip=${2:?}; shift 2 ;;
        --output) dest=${2:?}; shift 2 ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_check_dependencies ota-base

# local_warning DIR: the reminder printed at the end of a run whose base is release=no (--zip).
local_warning() {
    grep -qx release=no "$1/base.txt" 2>/dev/null || return 0
    cat >&2 <<EOF
- NOT FOR A RELEASE: base $(sed -n "s/^version=//p" "$1/base.txt") comes from a local ZIP, not from a published
  build. Its incrementals only serve a device that runs that very build (test builds, the developer's
  phone); scripts/ota_publish.sh leaves them out (release=no in base.txt).
EOF
}

# keep_existing VERSION: an existing complete base of VERSION at dest is kept (prints it and exits).
keep_existing() {
    if [[ -f $dest/base.txt && -f $dest/SHA256SUMS ]] && (cd -- "$dest" && sha256sum --quiet -c SHA256SUMS) 2>/dev/null; then
        [[ $(sed -n 's/^version=//p' "$dest/base.txt") == "$1" ]] || fail "$dest holds another version."
        echo "- Base $1 already in place: $dest" >&2
        local_warning "$dest"
        printf '%s\n' "$dest"; exit 0
    fi
    [[ ! -e $dest ]] || fail "$dest exists but is not a complete base (remove it first)."
}

# extract ZIP: its dynamic partitions into $work/base, each checked against the payload SHA-256, and
# the version and timestamp of its system.img into info_version and info_timestamp.
extract() {
    local zip=$1 names
    mkdir -p -- "$work/base"
    mapfile -t names < <(perl "$ROOT/scripts/payload_extract.pl" list "$zip" | awk -F'\t' '$3 == "dynamic" {print $1}')
    (( ${#names[@]} )) || fail "${zip##*/}: no dynamic partition in its payload."
    echo "- Extracting ${names[*]}..." >&2
    perl "$ROOT/scripts/payload_extract.pl" extract "$zip" "$work/base" "${names[@]}" >&2 || fail 'payload extraction failed.'
    local info
    info=$(dump.erofs --cat --path=/system/etc/hyos_build_info.txt "$work/base/system.img" 2>/dev/null) ||
        fail 'hyos_build_info.txt not readable in the base system.img.'
    info_version=$(sed -n 's/^version=//p' <<< "$info"); info_timestamp=$(sed -n 's/^timestamp=//p' <<< "$info")
    [[ $info_version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $info_timestamp =~ ^[0-9]+$ ]] ||
        fail "unexpected hyos_build_info.txt in the base system.img: $(tr '\n' ' ' <<< "$info")"
}

# finish VERSION TIMESTAMP SOURCE [RELEASE]: base.txt (release=no for a local ZIP) and SHA256SUMS, then
# $work/base becomes dest.
finish() {
    printf 'version=%s\ntimestamp=%s\ndevice=%s\nsource=%s\n' "$1" "$2" "$device" "$3" > "$work/base/base.txt"
    [[ ${4:-} != no ]] || echo release=no >> "$work/base/base.txt"
    (cd -- "$work/base" && sha256sum -- *.img > SHA256SUMS)
    mkdir -p -- "${dest%/*}"
    mv -- "$work/base" "$dest"
    echo "- Base $1: $dest" >&2
    cat -- "$dest/SHA256SUMS" >&2
    printf '%s\n' "$dest"
    local_warning "$dest"
}

mkdir -p -- "$HYOS_OUT_DIR/ota"
work=$(mktemp -d "$HYOS_OUT_DIR/ota/.base.XXXXXX")
trap 'rm -rf -- "$work"' EXIT

if [[ -n $local_zip ]]; then
    [[ -f $local_zip ]] || fail "$local_zip not found."
    local_zip=$(readlink -f -- "$local_zip")
    if [[ -n $dest ]]; then
        [[ $want == latest ]] || keep_existing "$want"
    elif [[ $want != latest ]]; then
        dest="$HYOS_OUT_DIR/ota/base/$want"; keep_existing "$want"
    fi
    echo "- Base from the local ${local_zip##*/}" >&2
    extract "$local_zip"
    [[ $want == latest || $want == "$info_version" ]] || fail "${local_zip##*/} holds $info_version, not $want."
    if [[ -z $dest ]]; then
        dest="$HYOS_OUT_DIR/ota/base/$info_version"
        if [[ -e $dest ]]; then
            # Same version already extracted: kept when it is these very images.
            if [[ -f $dest/SHA256SUMS ]] && (cd -- "$work/base" && sha256sum --quiet -c "$dest/SHA256SUMS") 2>/dev/null; then
                echo "- Base $info_version already in place with these images: $dest" >&2
                local_warning "$dest"
                printf '%s\n' "$dest"; exit 0
            fi
            fail "$dest exists with other images (remove it first)."
        fi
    fi
    finish "$info_version" "$info_timestamp" "file:${local_zip##*/}" no
    exit 0
fi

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
keep_existing "$version"

# Where relative parts live: the release of that version on GitHub, otherwise next to the manifest.
if [[ $manifest_url =~ ^(https://github\.com/[^/]+/[^/]+)/releases/ ]]; then
    part_base="${BASH_REMATCH[1]}/releases/download/$version/"
else
    part_base="${manifest_url%/*}/"
fi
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

extract "$zip"
rm -f -- "$zip"
[[ $info_version == "$version" && $info_timestamp == "$timestamp" ]] ||
    fail "the base system.img is $info_version ($info_timestamp), the manifest says $version ($timestamp)."
finish "$version" "$timestamp" "$manifest_url"
