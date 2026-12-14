#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: downloader for HyperOS ROMs (the Samsung firmware source was removed on 29/11/2026).
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
CATALOG='https://raw.githubusercontent.com/XiaomiFirmwareUpdater/miui-updates-tracker/master/data/latest.yml'
work=''
trap '[[ -z $work ]] || rm -rf -- "$work"' EXIT
trap 'echo "Interrupted. Run the same command to resume." >&2; exit 130' INT
fail() { echo "Error: $*" >&2; exit 1; }
# The list and the validation are centralized in dependencies.sh.
source "$ROOT/scripts/dependencies.sh"
check_dependencies() {
    hyos_check_dependencies "$provider" "$action" "${catalog:-https://catalog}"
}
token() { [[ $2 =~ ^[a-zA-Z0-9_-]+$ ]] || fail "Invalid value for $1: $2"; }
help() {
    cat <<'EOF'
Usage: scripts/downloader.sh hyperos <list|download> [options]
       scripts/downloader.sh --check-deps
       scripts/downloader.sh hyperos check-deps

Operations check all required dependencies before starting.
check-deps only checks; returns 1 if any are missing or incompatible.

Common:
  --config FILE        Source references in KEY=value format
  --output DIRECTORY   Download base directory (default: out/downloads/)
  --version VERSION    Select an exact version
  --latest             Select the latest available version

HyperOS (curl, jq and Mike Farah's yq v4, written in Go):
  --device CODENAME    Required donor; includes regional variants
  --region SUFFIX      E.g. MIXM, CNXM, EUXM; required for download
  --method TYPE        Recovery or Fastboot; required for download
  --android N          Filter by Android major version
  --branch CHANNEL     Default: Stable
  --catalog SOURCE     HTTPS URL or local YAML/JSON file

Examples:
  scripts/downloader.sh hyperos list --device duchamp
  scripts/downloader.sh hyperos download --device duchamp --region MIXM --method Recovery --latest
EOF
}
[[ $# -gt 0 ]] || { help; exit 0; }
[[ $1 != --help && $1 != -h ]] || { help; exit 0; }
if [[ $1 == --check-deps ]]; then
    [[ $# -eq 1 ]] || fail '--check-deps takes no arguments.'
    provider=all action=check-deps
    check_dependencies
    exit 0
fi
[[ $# -ge 2 ]] || fail 'Provide source and action; see --help.'
provider=$1 action=$2
shift 2
[[ $provider == hyperos ]] || fail 'Invalid source (only hyperos).'
[[ $action == list || $action == download || $action == check-deps ]] || fail 'Invalid action.'
output="$HYOS_OUT_DIR/downloads" version='' latest=false
device='' region='' method='' android='' branch=Stable catalog=$CATALOG
config=''
device_explicit=false region_explicit=false method_explicit=false android_explicit=false branch_explicit=false
while [[ $# -gt 0 ]]; do
    option=$1
    shift
    case $option in
        --help|-h) help; exit 0 ;;
        --latest) latest=true; continue ;;
        --output|--version|--config) ;;
        --device|--region|--method|--android|--branch|--catalog) ;;
        *) fail "Unknown option: $option" ;;
    esac
    [[ $# -gt 0 && -n $1 && $1 != --* ]] || fail "Provide a value for $option."
    case $option in
        --output) output=$1 ;;
        --version) version=$1 ;;
        --config) [[ -z $config ]] || fail 'Provide only one --config.'; config=$1 ;;
        --device) device=$1; device_explicit=true ;;
        --region) region=${1^^}; region_explicit=true ;;
        --method) method=$1; method_explicit=true ;;
        --android) android=$1; android_explicit=true ;;
        --branch) branch=$1; branch_explicit=true ;;
        --catalog) catalog=$1 ;;
    esac
    shift
done
if [[ -n $config ]]; then
    [[ -f $config && -r $config ]] || fail "Configuration not found or unreadable: $config"
    config_version=''
    config_device='' config_region='' config_method='' config_android='' config_branch=''
    declare -A config_keys=()
    # Read as data: never execute the file with source or eval.
    while IFS= read -r line || [[ -n $line ]]; do
        line=${line%$'\r'}
        [[ -z $line || $line == \#* ]] && continue
        [[ $line == *=* ]] || fail "Invalid line in configuration: $line"
        key=${line%%=*} value=${line#*=}
        case "$provider/$key" in
            hyperos/DEVICE|hyperos/REGION|hyperos/METHOD|hyperos/VERSION|hyperos/ANDROID|hyperos/BRANCH) ;;
            *) fail "Unknown key in $provider configuration: $key" ;;
        esac
        [[ -z ${config_keys[$key]:-} ]] || fail "Repeated key in configuration: $key"
        config_keys[$key]=1
        [[ -n $value ]] || fail "Empty value in configuration: $key"
        case $key in
            DEVICE) token DEVICE "$value"; config_device=$value ;;
            REGION) token REGION "$value"; config_region=${value^^} ;;
            METHOD)
                [[ $value == Recovery || $value == Fastboot ]] || fail 'METHOD must be Recovery or Fastboot.'
                config_method=$value ;;
            ANDROID)
                [[ $value =~ ^[0-9]+$ ]] || fail 'ANDROID must be the major version, e.g. 14.'
                config_android=$value ;;
            BRANCH) config_branch=$value ;;
            VERSION)
                [[ $value == latest || $value =~ ^[a-zA-Z0-9._/-]+$ ]] || fail 'Invalid VERSION in configuration.'
                config_version=$value ;;
        esac
    done < "$config"
    [[ -n $config_device && -n $config_method ]] || fail 'The HyperOS configuration must contain DEVICE and METHOD.'
    [[ $device_explicit == true ]] || device=$config_device
    [[ $region_explicit == true ]] || region=$config_region
    [[ $method_explicit == true ]] || method=$config_method
    [[ $android_explicit == true ]] || android=$config_android
    [[ $branch_explicit == true || -z $config_branch ]] || branch=$config_branch
    if [[ -n $config_version && -z $version && $latest == false ]]; then
        if [[ $config_version == latest ]]; then latest=true; else version=$config_version; fi
    fi
fi
if [[ $action == check-deps ]]; then
    check_dependencies
    exit 0
fi
[[ -z $version || $latest == false ]] || fail '--version and --latest are mutually exclusive.'
if [[ $action == download ]]; then
    [[ -n $version || $latest == true ]] || fail 'Select --version or --latest.'
fi
token --device "$device"
[[ -z $region ]] || token --region "$region"
[[ -z $android || $android =~ ^[0-9]+$ ]] || fail '--android must be the major version, e.g. 14.'
[[ -z $method || $method == Recovery || $method == Fastboot ]] || fail '--method must be Recovery or Fastboot.'
if [[ $action == download ]]; then
    [[ -n $region && -n $method ]] || fail 'To download, provide --region and --method.'
fi
check_dependencies
work=$(mktemp -d)
if [[ $catalog == https://* ]]; then
    curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' \
        --retry 3 --connect-timeout 30 --max-time 120 --output "$work/catalog.yml" "$catalog"
else
    [[ -f $catalog ]] || fail "Local catalog not found: $catalog"
    cp -- "$catalog" "$work/catalog.yml"
fi
yq -o=json '.' "$work/catalog.yml" > "$work/catalog.json"
jq -e 'type == "array" and all(.[]; type == "object")' "$work/catalog.json" >/dev/null || fail 'Invalid catalog: a list of ROMs was expected.'
jq --arg device "$device" --arg region "$region" --arg method "$method" \
    --arg android "$android" --arg branch "$branch" --arg version "$version" '
    [.[] | select(
        ((.codename // "") == $device or ((.codename // "") | startswith($device + "_")))
        and ((.version // "") | startswith("OS"))
        and ($region == "" or ((.version // "") | endswith($region)))
        and ($method == "" or .method == $method)
        and ($android == "" or ((.android | tostring | split(".")[0]) == $android))
        and .branch == $branch
        and ($version == "" or .version == $version))]
    | unique_by(.link) | sort_by([(.date | tostring), .version]) | reverse
' "$work/catalog.json" > "$work/selected.json"
count=$(jq length "$work/selected.json")
[[ $count -gt 0 ]] || fail 'No HyperOS ROM found for the filters in the queried catalog.'
if [[ $action == list ]]; then
    jq -r '.[] | [.codename, .name, .version, .android, .branch, .method, .date, .size] | map(tostring) | join(" | ")' "$work/selected.json"
    exit 0
fi
variants=$(jq '[.[] | [.codename, .branch, .method]] | unique | length' "$work/selected.json")
[[ $variants -eq 1 ]] || fail 'Ambiguous selection. Refine --device, --branch and --method; see list.'
[[ -z $version || $count -eq 1 ]] || fail 'More than one package for this version. Refine the filters.'
jq '.[0]' "$work/selected.json" > "$work/rom.json"
code=$(jq -r '.codename' "$work/rom.json")
token codename "$code"
url=$(jq -r '.link' "$work/rom.json")
# Accepts only HTTPS package URLs and simple names, without interpreting escapes.
[[ $url =~ ^https://[a-zA-Z0-9.-]+(:[0-9]+)?/[^[:space:]\?#]+$ ]] || fail 'Invalid ROM link: use HTTPS without credentials, query or fragment.'
filename=${url##*/}
[[ $filename =~ ^[a-zA-Z0-9][a-zA-Z0-9._-]*\.(zip|tgz)$ ]] || fail 'Invalid file name in the catalog.'
expected=$(jq -r '(.md5 // "") | ascii_downcase' "$work/rom.json")
[[ $expected =~ ^[a-f0-9]{32}$ ]] || fail 'MD5 missing or invalid in the catalog.'
destination="$output/hyperos/$code"
mkdir -p -- "$destination"
# flock prevents two processes from writing to the same partial file at once.
exec {lock_fd}> "$destination/$filename.lock"
flock -n "$lock_fd" || fail 'A download is already in progress for this file.'
target="$destination/$filename"
partial="$target.part"
metadata="$partial.json"
jq -n --arg url "$url" --arg md5 "$expected" '{url: $url, md5: $md5}' > "$work/identity.json"
# Xiaomi serves the same packages from several hosts (same path), as scripts/blobs.sh found: a
# single connection is throttled after the first megabytes (about 0.6 MB/s on the Actions runner).
# mirror_urls prints the package URL on every Xiaomi host that answers an 8 MiB range, fastest
# first; a link on another host is used as is. aria2c then splits 16 connections over them.
xiaomi_hosts=(bkt-sgp-miui-ota-update-alisgp.oss-ap-southeast-1.aliyuncs.com cdnorg.d.miui.com bigota.d.miui.com)
mirror_urls() {
    local link=$1 host path h u speed list=''
    host=${link#https://}; host=${host%%/*}; path=${link#https://*/}
    if [[ " ${xiaomi_hosts[*]} " != *" $host "* ]]; then printf '%s\n' "$link"; return; fi
    for h in "$host" "${xiaomi_hosts[@]}"; do
        [[ $list != *"https://$h/"* ]] || continue
        u="https://$h/$path"
        speed=$(curl -sfL --proto '=https' -r 0-8388607 -o /dev/null -m 20 -w '%{speed_download}' -- "$u" 2>/dev/null) || speed=0
        speed=${speed%.*}
        printf '  %s: %s KiB/s\n' "$h" "$((speed / 1024))" >&2
        (( speed > 0 )) && list+="$speed $u"$'\n'
    done
    [[ -n $list ]] || list="1 $link"$'\n'
    printf '%s' "$list" | sort -rn | cut -d' ' -f2
}
verify() {
    local actual
    actual=$(md5sum < "$1")
    [[ ${actual%% *} == "$expected" ]]
}
if [[ -e $target ]]; then
    verify "$target" || fail "Existing file with wrong MD5: $target. Move or remove it to download again."
    echo "File already verified: $target"
else
    if [[ -e $partial ]]; then
        [[ -f $metadata ]] || fail "Partial file without identity: $partial. Move or remove the partial file."
        jq -e --slurpfile wanted "$work/identity.json" '. == $wanted[0]' "$metadata" >/dev/null || \
            fail "Partial file belongs to another package: $partial. Move or remove the partial file and its .json."
    fi
    cp -- "$work/identity.json" "$metadata"
    if [[ ! -f $partial ]] || ! verify "$partial"; then
        printf 'Downloading HyperOS: %s\n' "$filename" >&2
        if [[ ${HYOS_DOWNLOAD_ARIA2:-1} != 0 ]] && command -v aria2c >/dev/null; then
            mapfile -t urls < <(mirror_urls "$url")
            printf -- '- aria2c from: %s\n' "${urls[*]#https://}" >&2
            aria2c --max-connection-per-server=16 --split=16 --min-split-size=32M --file-allocation=none \
                --continue=true --max-tries=10 --retry-wait=10 --console-log-level=warn --summary-interval=60 \
                --download-result=hide --dir="$destination" --out="${partial##*/}" -- "${urls[@]}" >&2 ||
                fail 'aria2c download failed (run again to resume).'
        else
            curl --progress-bar --fail --location --proto '=https' --proto-redir '=https' --retry 5 \
                --connect-timeout 30 --continue-at - --output "$partial" "$url"
        fi
    fi
    verify "$partial" || fail "Wrong MD5: $partial. Remove the partial file and its .json before trying again."
    mv -- "$partial" "$target"
    rm -f -- "$metadata"
fi
jq --arg file "$filename" --arg md5 "$expected" \
    '. + {file: $file, verified_md5: $md5, catalog_credit: "XiaomiFirmwareUpdater/miui-updates-tracker"}' \
    "$work/rom.json" > "$work/manifest.json"
cp -- "$work/manifest.json" "$target.json"
echo "ROM verified: $target"
