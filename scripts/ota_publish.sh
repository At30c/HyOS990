#!/usr/bin/env bash
# HyOS990: publishes the recovery ZIP as an OTA for the Updater (port/product/ROM updater).
#
# Model: scripts/fota_release.py from ShitStockMod (fork At30c/ShitStockModOrSomething of UN1CA
# by Salvo Giangreco, GPL-3.0-or-later), rewritten in Bash: parts below the 2 GiB limit of
# GitHub releases, JSON manifest and upload to a draft release.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/device.sh"

help() {
    cat <<'TXT'
Usage: scripts/ota_publish.sh prepare [--device DEVICE] [--zip ZIP] [--changelog FILE]
       scripts/ota_publish.sh upload  [--device DEVICE] [--repo OWNER/REPOSITORY]
       scripts/ota_publish.sh save-base [--device DEVICE]
       scripts/ota_publish.sh check-deps

prepare  Reads version and timestamp from hyos_build_info.txt inside the ZIP (default: the
         newest recovery ZIP in out/package/<device>), splits the ZIP into 2000 MiB parts and
         generates the ota-<device>.json manifest in out/ota/<device>/<version>/. No network.
         --changelog: text file, one change per line (empty lines ignored).
         Incrementals: every HyOS990_<device>_<version>_from_<base>_ota.zip next to the full A/B
         ZIP (scripts/ota_payload.sh --base), with its ota_info_from_<base>.txt, becomes an
         "incrementals" entry of the build (base_version, base_timestamp, filename, size, md5,
         parts, payload); the Updater gets it as IncrementRom on a device at that base.
         One whose base is not a published build (base_release=no: scripts/ota_base.sh --zip) is
         left out with a notice: it only serves the device that runs that build.
upload   Uploads the parts and the manifest of the last preparation to release <version>
         (created as a draft if missing). The repository comes from --repo or from OTA_MANIFEST
         in configs/version.conf (https://github.com/OWNER/REPOSITORY/releases/...).
         Then runs save-base (HYOS_OTA_NO_SAVE_BASE=1 skips it).
save-base  Copies the images of the last A/B OTA (scripts/ota_payload.sh origin.txt, hashes checked)
         to out/ota/base/<version>/ with base.txt and SHA256SUMS, the base of the next
         incremental, and deletes the older bases (only the last release is kept).

The manifest only takes effect once the release is published as the latest:
  gh release edit <version> -R OWNER/REPOSITORY --draft=false --latest
The same version must not be published twice: the Updater confirms success by comparing
ro.hyos.version with the installed version (change VERSION in configs/version.conf on every
release). The default device is y2s.
TXT
}

action=${1:-}; shift || true
case $action in -h|--help|'') help; exit 0 ;; prepare|upload|save-base|check-deps) ;; *) fail "Unknown action: $action" ;; esac
hyos_check_dependencies ota-publish "$action"
[[ $action != check-deps ]] || exit 0

device=y2s zip='' changelog='' repo=''
while [[ $# -gt 0 ]]; do
    case $1 in
        --device) device=${2:-} ;; --zip) zip=${2:-} ;; --changelog) changelog=${2:-} ;; --repo) repo=${2:-} ;;
        *) fail "Unknown option: $1" ;;
    esac
    shift 2 || fail "Provide a value for $1."
done
hyos_device_valid "$device" || fail "Invalid device: $device"
hyos_load_device "$device" || exit 1
# One ROM for several models (SHARED_DEVICES): one set of files, one manifest per device.
mapfile -t devices < <(cut -d'|' -f1 <<< "$HYOS_DEV_SHARED_TABLE")
pkg_name=$(hyos_package_name)
for other in $(hyos_devices); do
    [[ $other != "$device" ]] || continue
    if (hyos_load_device "$other" && [[ " ${HYOS_DEV_SHARED_DEVICES:-} " == *" $device "* ]]); then
        fail "$device is served by the ROM of $other; publish with --device $other."
    fi
done
base="$HYOS_OUT_DIR/ota/$device"
PART_SIZE=${HYOS_OTA_PART_SIZE:-$((2000 * 1024 * 1024))}  # HYOS_OTA_PART_SIZE: tests only

store_root="$HYOS_OUT_DIR/ota/base"

# entry ZIP NAME DEST: splits ZIP into DEST/NAME.NNN and prints the manifest object
# {filename, size, md5, parts[, payload]}.
entry() {
    local zip=$1 name=$2 dest=$3 size md5 parts=() p sum=0 payload=null
    size=$(stat -c %s -- "$zip")
    printf -- '- %s: %s bytes; computing the MD5...\n' "${zip##*/}" "$size" >&2
    md5=$(md5sum -- "$zip" | cut -c1-32)
    printf -- '- Splitting into 2000 MiB parts...\n' >&2
    split -b "$PART_SIZE" -d -a 3 --numeric-suffixes=1 -- "$zip" "$dest/$name."
    for p in "$dest/$name".[0-9][0-9][0-9]; do parts+=("$p"); done
    (( ${#parts[@]} > 0 )) || fail 'split produced no parts.'
    for p in "${parts[@]}"; do sum=$((sum + $(stat -c %s -- "$p"))); done
    (( sum == size )) || fail "sum of parts ($sum) differs from the ZIP ($size)."
    # A/B OTA ZIP: the payload_properties.txt values and the offset of the stored payload.bin, for
    # the Updater's Payload object (FILEHASH, FILESIZE, METAHASH, METASIZE, BINOFFSET).
    if unzip -Z1 -- "$zip" | grep -qx payload.bin; then
        local props lh nl el off
        props=$(unzip -p -- "$zip" payload_properties.txt)
        unzip -Z -v -- "$zip" payload.bin | grep -q 'compression method: *none (stored)' || fail 'payload.bin is not stored.'
        lh=$(unzip -Z -v -- "$zip" payload.bin | sed -n 's/.*offset of local header from start of archive: *\([0-9]*\).*/\1/p')
        nl=$(od -An -tu2 -j $((lh + 26)) -N 2 -- "$zip" | tr -d ' ')
        el=$(od -An -tu2 -j $((lh + 28)) -N 2 -- "$zip" | tr -d ' ')
        off=$((lh + 30 + nl + el))
        [[ $(head -c $((off + 4)) -- "$zip" | tail -c 4) == CrAU ]] || fail 'no payload magic at the payload offset.'
        payload=$(jq -n --arg fh "$(sed -n 's/^FILE_HASH=//p' <<< "$props")" --arg mh "$(sed -n 's/^METADATA_HASH=//p' <<< "$props")" \
            --argjson fs "$(sed -n 's/^FILE_SIZE=//p' <<< "$props")" --argjson ms "$(sed -n 's/^METADATA_SIZE=//p' <<< "$props")" \
            --argjson off "$off" '{file_hash: $fh, file_size: $fs, metadata_hash: $mh, metadata_size: $ms, offset: $off}')
        printf -- '- A/B OTA: payload at offset %s\n' "$off" >&2
    fi
    jq -n --arg filename "$name" --argjson size "$size" --arg md5 "$md5" --argjson payload "$payload" \
        --argjson parts "$(for p in "${parts[@]}"; do jq -n --arg url "${p##*/}" --argjson size "$(stat -c %s -- "$p")" '{url: $url, size: $size}'; done | jq -s -c .)" \
        '{filename: $filename, size: $size, md5: $md5, parts: $parts} + (if $payload == null then {} else {payload: $payload} end)'
}

prepare() {
    if [[ -z $zip ]]; then
        # A/B OTA ZIPs (scripts/ota_payload.sh) come first: A/B devices only take those.
        zip=$(ls -t -- "$HYOS_OUT_DIR"/ota/"$device"*/HyOS990_"$device"_*_ota.zip 2>/dev/null | grep -v '_from_' | head -1 || true)
        [[ -n $zip ]] || \
        zip=$(ls -t -- "$HYOS_OUT_DIR/package/$device"*/HyOS990_"$pkg_name"_*.zip 2>/dev/null | grep -v '_kernel_' | head -1 || true)
        [[ -n $zip ]] || fail "No recovery ZIP in out/package/$device (run ./build.sh $device package --format zip)."
    fi
    [[ -f $zip ]] || fail "ZIP missing: $zip"
    local info version ts zip_device dest full incs='[]' inc iv its bv bts iinfo
    info=$(unzip -p -- "$zip" hyos_build_info.txt 2>/dev/null) || \
        fail 'ZIP without hyos_build_info.txt (built before OTA support or without the system/ROM identification module).'
    version=$(sed -n 's/^version=//p' <<< "$info")
    ts=$(sed -n 's/^timestamp=//p' <<< "$info")
    zip_device=$(sed -n 's/^device=//p' <<< "$info")
    [[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $ts =~ ^[0-9]+$ ]] || fail "Invalid hyos_build_info.txt: $info"
    [[ $zip_device == "$device" ]] || fail "ZIP is for $zip_device, not $device."
    dest="$base/$version"
    [[ ! -e $dest ]] || fail "$dest already exists; version $version was already prepared (change VERSION or delete the directory)."
    mkdir -p -- "$dest"
    printf -- '- Version %s, timestamp %s\n' "$version" "$ts" >&2
    full=$(entry "$zip" "HyOS990_${pkg_name}_${version}.zip" "$dest")
    # Incrementals of the same build (scripts/ota_payload.sh --base), from the same directory.
    shopt -s nullglob
    for inc in "${zip%/*}"/HyOS990_"$device"_"$version"_from_*_ota.zip; do
        bv=${inc##*_from_}; bv=${bv%_ota.zip}
        iinfo="${zip%/*}/ota_info_from_$bv.txt"
        [[ -f $iinfo ]] || fail "info file missing for ${inc##*/}: $iinfo"
        if grep -qx base_release=no "$iinfo"; then
            printf -- '- Left out: %s (its base %s is a local build, not a published release)\n' "${inc##*/}" "$bv" >&2
            continue
        fi
        bts=$(sed -n 's/^base_timestamp=//p' "$iinfo")
        iv=$(unzip -p -- "$inc" hyos_build_info.txt | sed -n 's/^version=//p')
        its=$(unzip -p -- "$inc" hyos_build_info.txt | sed -n 's/^timestamp=//p')
        [[ $bv =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $bts =~ ^[0-9]+$ ]] || fail "invalid base in $iinfo"
        [[ $iv == "$version" && $its == "$ts" ]] || fail "${inc##*/} is not the same build as ${zip##*/}."
        (( bts < ts )) || fail "${inc##*/}: base $bts is not older than $ts."
        printf -- '- Incremental from %s (%s)\n' "$bv" "$bts" >&2
        incs=$(jq -c --argjson e "$(entry "$inc" "HyOS990_${pkg_name}_${version}_from_${bv}.zip" "$dest")" \
            --arg bv "$bv" --argjson bts "$bts" '. + [{base_version: $bv, base_timestamp: $bts} + $e]' <<< "$incs")
    done
    shopt -u nullglob
    local lines='[]' d
    if [[ -n $changelog ]]; then
        [[ -f $changelog ]] || fail "changelog missing: $changelog"
        lines=$(jq -R -s -c 'split("\n") | map(sub("\\s+$"; "")) | map(select(length > 0))' < "$changelog")
    fi
    for d in "${devices[@]}"; do
        jq -n --arg device "$d" --arg version "$version" --argjson timestamp "$ts" --argjson changelog "$lines" \
        --argjson full "$full" --argjson incs "$incs" \
        '{device: $device, builds: [{version: $version, timestamp: $timestamp} + $full + {changelog: $changelog}
          + (if ($incs | length) == 0 then {} else {incrementals: $incs} end)]}' > "$dest/ota-$d.json"
    done
    # The A/B OTA directory of the build (origin.txt), for save-base after the upload.
    [[ ! -f ${zip%/*}/origin.txt ]] || cp -- "${zip%/*}/origin.txt" "$dest/origin.txt"
    ln -sfn -- "$version" "$base/latest"
    printf -- '- Ready in %s: manifests for %s, %s incremental(s)\n' "$dest" "${devices[*]}" "$(jq length <<< "$incs")" >&2
}

# save-base: images of the last prepared A/B OTA become the base of the next incremental.
save_base() {
    [[ -L $base/latest && -d $base/latest ]] || fail "Nothing prepared for $device (run prepare)."
    local dir version ts origin images target tmp old
    dir=$(readlink -f -- "$base/latest"); version=${dir##*/}
    origin="$dir/origin.txt"
    [[ -f $origin ]] || fail "$origin missing (prepare an A/B OTA from scripts/ota_payload.sh)."
    images=$(sed -n 's/^images=//p' "$origin")
    ts=$(jq -r '.builds[0].timestamp' "$dir/ota-$device.json")
    [[ -d $images && $ts =~ ^[0-9]+$ ]] || fail "images directory or timestamp missing ($images)."
    target="$store_root/$version"
    if [[ -f $target/base.txt ]] && grep -qx "timestamp=$ts" "$target/base.txt"; then
        printf -- '- Base %s already saved.\n' "$version" >&2; return 0
    fi
    mkdir -p -- "$store_root"
    tmp=$(mktemp -d "$store_root/.save.XXXXXX")
    printf -- '- Saving the %s images as the next incremental base...\n' "$version" >&2
    grep -E '^[0-9a-f]{64}  [a-z_]+\.img$' "$origin" > "$tmp/SHA256SUMS"
    while read -r _ img; do cp -- "$images/$img" "$tmp/$img"; done < "$tmp/SHA256SUMS"
    [[ ! -f $images/compression ]] || cp -- "$images/compression" "$tmp/compression"
    (cd -- "$tmp" && sha256sum --quiet -c SHA256SUMS) || { rm -rf -- "$tmp"; fail "the images in $images changed since the OTA was built; rebuild the OTA."; }
    printf 'version=%s\ntimestamp=%s\ndevice=%s\nsource=%s\n' "$version" "$ts" "$device" "$images" > "$tmp/base.txt"
    rm -rf -- "$target"; mv -- "$tmp" "$target"
    for old in "$store_root"/*/; do
        old=${old%/}; [[ $old == "$target" ]] && continue
        printf -- '- Deleting the older base %s\n' "${old##*/}" >&2
        rm -rf -- "$old"
    done
}

upload() {
    [[ -L $base/latest && -d $base/latest ]] || fail "Nothing prepared for $device (run prepare)."
    local dir version d manifests=()
    dir=$(readlink -f -- "$base/latest"); version=${dir##*/}
    for d in "${devices[@]}"; do
        [[ -f $dir/ota-$d.json ]] || fail "manifest missing: $dir/ota-$d.json"
        manifests+=("$dir/ota-$d.json")
    done
    if [[ -z $repo ]]; then
        local url; url=$(sed -n 's/^OTA_MANIFEST=//p' "$ROOT/configs/version.conf" | tail -1)
        [[ $url =~ ^https://github\.com/([^/]+/[^/]+)/releases/ ]] || \
            fail 'Provide --repo OWNER/REPOSITORY (OTA_MANIFEST does not point to GitHub releases).'
        repo=${BASH_REMATCH[1]}
    fi
    [[ $repo =~ ^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$ ]] || fail "Invalid repository: $repo"
    if ! gh release view "$version" -R "$repo" >/dev/null 2>&1; then
        gh release create "$version" -R "$repo" --draft --title "HyOS990 $version" \
            --notes "HyOS990 $version for ${devices[*]}. System update for the HyOS990 Updater (virtual A/B); these parts are not a recovery ZIP. Fresh installs and bug reports: https://github.com/At30c/HyOS990 (docs/install.md, Issues)."
    fi
    local files=("$dir"/HyOS990_*.zip.[0-9][0-9][0-9] "${manifests[@]}")
    gh release upload "$version" -R "$repo" --clobber "${files[@]}"
    printf -- '- Uploaded to %s (release %s, draft). To make it live in the Updater:\n  gh release edit %s -R %s --draft=false --latest\n' \
        "$repo" "$version" "$version" "$repo" >&2
    [[ ${HYOS_OTA_NO_SAVE_BASE:-} == 1 || ! -f $dir/origin.txt ]] || save_base
}

case $action in save-base) save_base ;; *) "$action" ;; esac
