#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: extraction of the downloaded HyperOS firmware (the Samsung source was removed on
# 29/11/2026; the LineageOS vendor is extracted by scripts/lineage_vendor.sh).
# Level 1: unpacks the package into package/. Level 2: splits the super partitions.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
trap 'echo "Extraction interrupted. Run the same command to resume from the last completed step." >&2; exit 130' INT
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
# Central dependency catalog (defines HYOS_OUT_DIR) and progress bar.
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/progress.sh"

help() {
    cat <<'EOF'
Usage: scripts/extractor.sh hyperos [extract] [options]
       scripts/extractor.sh hyperos check-deps

Unpacks the downloaded firmware and splits the super partitions, with a progress
bar on each step. Completed steps are skipped on a new run.

Options:
  --input FILE         Downloaded package. Default: the only package in <downloads>/<source>/
  --downloads DIR      Base where the default package is searched (default: out/downloads/)
                       (HyperOS requires the .json manifest written by the downloader)
  --config FILE        HyperOS donor configuration (DEVICE, REGION, VERSION): only its package is
                       considered, when others are downloaded too
  --version VER        Only this version (overrides the configuration)
  --output DIRECTORY   Extraction base (default: out/extract/)
  --keep-intermediate  Keep super.img, the package content and the
                       partition images (by default, everything is deleted at the end)
  --force              Delete the existing extraction of this version and redo it
  --skip-filesystems   Stop at level 2 (do not mount or copy the partition contents)

Result: <output>/<source>/<device>/<version>/
  fs/<partition>/      Level 3: partition contents (rootless FUSE mount)
  config/              fs_config-<partition>, file_context-<partition> and avb/<partition>.toml
                       (AVB metadata of the original image, template for the images stage)
  partitions/          Only filesystems.txt with the type of each partition
After level 3, the package content (zip/tar/tgz) and the partition images are
deleted; --keep-intermediate keeps them in package/ and partitions/.
userdata.img is ignored: it is not used in the port.
EOF
}

[[ $# -gt 0 ]] || { help; exit 0; }
[[ $1 != --help && $1 != -h ]] || { help; exit 0; }
provider=$1
shift
[[ $provider == hyperos ]] || fail 'Invalid source; use hyperos.'
action=extract
if [[ $# -gt 0 && ( $1 == extract || $1 == check-deps ) ]]; then action=$1; shift; fi
input='' config='' want_version='' output="$HYOS_OUT_DIR/extract" downloads="$HYOS_OUT_DIR/downloads" keep=false force=false skip_fs=false
while [[ $# -gt 0 ]]; do
    option=$1
    shift
    case $option in
        --help|-h) help; exit 0 ;;
        --keep-intermediate) keep=true; continue ;;
        --force) force=true; continue ;;
        --skip-filesystems) skip_fs=true; continue ;;
        --input|--output|--downloads|--config|--version) ;;
        *) fail "Unknown option: $option" ;;
    esac
    [[ $# -gt 0 && -n $1 && $1 != --* ]] || fail "Provide a value for $option."
    case $option in
        --input) input=$1 ;;
        --output) output=$1 ;;
        --downloads) downloads=$1 ;;
        --config) config=$1 ;;
        --version) want_version=$1 ;;
    esac
    shift
done

hyos_check_dependencies "extract-$provider" "$action"
[[ $action != check-deps ]] || exit 0

# Donor of the configuration: file names are <codename>[_<region>]_images_OS<version>_..., and the
# version ends with the region (CNXM, MIXM).
wanted() { # wanted PACKAGE
    local n=${1##*/}
    [[ -n $config || -n $want_version ]] || return 0
    [[ $n =~ ^([a-z0-9]+(_[a-z0-9]+)*)_images_(OS[A-Za-z0-9.]+)_ ]] || return 1
    local code=${BASH_REMATCH[1]} ver=${BASH_REMATCH[3]}
    [[ -z $c_device || $code == "$c_device" || $code == "$c_device"_* ]] || return 1
    case ${want_version:-latest} in
        latest) [[ $ver == *"$c_region" ]] ;;
        *) [[ $ver == "$want_version" ]] ;;
    esac
}
c_device='' c_region=''
if [[ -n $config ]]; then
    [[ -f $config && -r $config ]] || fail "HyperOS configuration not found or unreadable: $config"
    conf_value() { sed -n "s/^[[:space:]]*$1=[[:space:]]*\([^[:space:]]*\).*/\1/p" "$config" | tail -1; }
    c_device=$(conf_value DEVICE) c_region=$(conf_value REGION)
    [[ -n $c_device ]] || fail "DEVICE missing from $config."
    want_version=${want_version:-$(conf_value VERSION)}
fi

# Finds the default package: exactly one candidate in out/downloads/<source>/.
if [[ -z $input ]]; then
    shopt -s nullglob globstar
    candidates=()
    for file in "$downloads"/hyperos/**/*.tgz; do
        [[ -f $file.json ]] && wanted "$file" && candidates+=("$file")
    done
    shopt -u nullglob globstar
    [[ ${#candidates[@]} -gt 0 ]] || fail "No $provider package ${config:+of $c_device ${c_region:-any region} ${want_version:-latest} }downloaded in $downloads/$provider/. Run the download first."
    [[ ${#candidates[@]} -eq 1 ]] || fail "More than one $provider package found; choose with --input: ${candidates[*]}"
    input=${candidates[0]}
fi
[[ -f $input && -r $input ]] || fail "Package not found or unreadable: $input"
input=$(readlink -f -- "$input")
name=${input##*/}

# Identifies device and version to name the destination.
[[ -f $input.json ]] && grep -q '"verified_md5"' "$input.json" || \
    fail "Downloader manifest missing: $input.json. Download with scripts/downloader.sh to verify the MD5."
# Regional codenames have an underscore: nezha_global, nezha_eea_global.
[[ $name =~ ^([a-z0-9]+(_[a-z0-9]+)*)_images_(OS[A-Za-z0-9.]+)_ ]] || fail "HyperOS Fastboot package name not recognized: $name"
device=${BASH_REMATCH[1]} version=${BASH_REMATCH[3]}
[[ $name == *.tgz ]] || fail 'Only HyperOS Fastboot packages (.tgz) are supported in this stage.'

destination="$output/$provider/$device/$version"
mkdir -p -- "$output"
output=$(readlink -f -- "$output")
destination="$output/$provider/$device/$version"
mkdir -p -- "$output/.locks"
exec {lock_fd}> "$output/.locks/$provider-$device-$version.lock"
flock -n "$lock_fd" || fail "An extraction is already in progress in $destination."

extraction_present() {
    local path count=0 mode expected digest
    [[ -s $destination/.stamps/extract.done && -s $destination/.stamps/extract.files ]] || return 1
    { read -r mode; read -r expected; } < "$destination/.stamps/extract.done" || return 1
    digest=$(sha256sum < "$destination/.stamps/extract.files")
    [[ ${digest%% *} == "$expected" ]] || return 1
    [[ $skip_fs == true || $mode == fs ]] || return 1
    while IFS= read -r -d '' path; do
        [[ -e $destination/$path || -L $destination/$path ]] || return 1
        count=$((count + 1))
    done < "$destination/.stamps/extract.files"
    (( count > 0 ))
}
record_extraction() {
    local temp scope mode=fs digest
    temp=$(mktemp "$destination/.stamps/.files.XXXXXX")
    (cd -- "$destination"; for scope in fs config partitions package; do
        [[ ! -d $scope ]] || find "$scope" -print0
    done) > "$temp"
    mv -- "$temp" "$destination/.stamps/extract.files"
    [[ $skip_fs != true ]] || mode=partitions
    digest=$(sha256sum < "$destination/.stamps/extract.files")
    printf '%s\n%s\n' "$mode" "${digest%% *}" > "$destination/.stamps/extract.done"
}
legacy_extraction_present() {
    local file type bytes partition line path relative
    [[ -f $destination/.stamps/cleaned.done && -s $destination/partitions/filesystems.txt ]] || return 1
    while IFS=$'\t' read -r file type bytes; do
        [[ $type == ext4 || $type == erofs ]] || continue
        partition=${file%.img}; partition=${partition%_a}
        [[ $partition != *_b ]] || continue
        [[ -d $destination/fs/$partition && -f $destination/config/fs_config-$partition &&
           -f $destination/config/file_context-$partition ]] || return 1
        while IFS= read -r line; do
            [[ $line =~ ^(.*)\ [0-9]+\ [0-9]+\ [0-7]+\ capabilities=0x[[:xdigit:]]+$ ]] || return 1
            path=${BASH_REMATCH[1]}
            [[ -n $path ]] || continue
            relative=$path
            if [[ $partition != system || ! -d $destination/fs/system/system ]]; then
                relative=${path#"$partition/"}
                [[ $relative != "$partition" ]] || relative=''
            fi
            [[ -e $destination/fs/$partition/$relative || -L $destination/fs/$partition/$relative ]] || return 1
        done < "$destination/config/fs_config-$partition"
    done < "$destination/partitions/filesystems.txt"
}
if [[ $force == false ]]; then
    if [[ ! -f $destination/.stamps/extract.done ]] && legacy_extraction_present; then
        record_extraction
    fi
    if extraction_present; then
        info "$provider extraction already available; reusing it."
        printf '%s\n' "$destination"
        exit 0
    fi
    if [[ -f $destination/.stamps/extract.done || -f $destination/.stamps/cleaned.done ]]; then
        info "$provider extraction files missing; redoing from the firmware."
        force=true
    fi
fi
if [[ $force == true && -e $destination ]]; then
    info "Removing previous extraction: $destination"
    # The level 3 copy may have directories without write permission (e.g. 0555).
    chmod -R u+rwX -- "$destination" 2>/dev/null || true
    rm -rf -- "$destination"
fi
mkdir -p -- "$destination/.stamps"
info "Extracting $provider $device $version"
info "  Source:      $input"
info "  Destination: $destination"

remove_intermediate() { [[ $keep == true ]] || rm -f -- "$@"; }

unpack_hyperos() {
    local staging="$destination/package.tmp"
    rm -rf -- "$staging"
    mkdir -p -- "$staging"
    hyos_progress "Unpacking tgz" "$(stat -c %s -- "$input")" read "$input" -- \
        tar -xzf "$input" -C "$staging" --strip-components=1 --no-same-owner --exclude='*/images/userdata.img'
    mv -- "$staging" "$destination/package"
}

describe_filesystems() {
    local directory=$1 file type magic
    : > "$directory/filesystems.txt"
    for file in "$directory"/*.img; do
        [[ -f $file ]] || continue
        type=unknown
        if [[ ! -s $file ]]; then
            type=empty
        else
            magic=$(od -An -tx1 -j 1080 -N 2 -- "$file" | tr -d ' \n')
            [[ $magic != 53ef ]] || type=ext4
            magic=$(od -An -tx1 -j 1024 -N 4 -- "$file" | tr -d ' \n')
            [[ $magic != e2e1f5e0 ]] || type=erofs
        fi
        printf '%s\t%s\t%s\n' "${file##*/}" "$type" "$(stat -c %s -- "$file")" >> "$directory/filesystems.txt"
    done
}

split_super() {
    local super=$1 staging="$destination/partitions.tmp" raw magic
    [[ -f $super ]] || fail "super.img not found in package/: ${super#"$destination"/}"
    rm -rf -- "$staging"
    mkdir -p -- "$staging"
    raw=$super
    magic=$(od -An -tx1 -N 4 -- "$super" | tr -d ' \n')
    if [[ $magic == 3aff26ed ]]; then
        raw="$destination/super.raw.img"
        hyos_progress "Converting sparse super" "$(stat -c %s -- "$super")" read "$super" -- \
            simg2img "$super" "$raw"
    fi
    hyos_progress "Splitting super partitions" "$(stat -c %s -- "$raw")" read "$raw" -- \
        bash -c 'lpunpack "$1" "$2" >&2' _ "$raw" "$staging"
    describe_filesystems "$staging"
    mv -- "$staging" "$destination/partitions"
    [[ $raw == "$super" ]] || rm -f -- "$raw"
    remove_intermediate "$super"
}

# After level 3: keeps only what the next stages use and deletes the package content
# (zip/tar/tgz) and the partition images (project rule: none of that is kept).
#   - config/avb/<image>.toml: AVB metadata of each image with a footer (template for
#     the hash tree and FEC in the images stage);
#   - partitions/filesystems.txt (partition types, read by later runs).
finalize_extraction() {
    local img name
    if [[ $keep == true ]]; then info 'Package and partition images kept (--keep-intermediate).'; return 0; fi
    [[ ! -f $destination/.stamps/cleaned.done ]] || return 0
    mkdir -p -- "$destination/config/avb"
    for img in "$destination"/partitions/*.img; do
        [[ -f $img && $(tail -c 64 -- "$img" | head -c 4 | tr -d '\0') == AVBf ]] || continue
        name=${img##*/}; name=${name%.img}
        avbroot avb unpack -q -i "$img" --output-info "$destination/config/avb/$name.toml" --no-output-raw \
            --log-level warn || fail "Unreadable AVB metadata in ${img##*/}."
    done
    rm -f -- "$destination"/partitions/*.img
    chmod -R u+rwX -- "$destination/package" 2>/dev/null || true
    rm -rf -- "$destination/package"
    : > "$destination/.stamps/cleaned.done"
    info "Package content and partition images deleted (fs/ and config/ are kept)."
}

if [[ -f $destination/.stamps/package.done ]]; then
    info 'Level 1 (package) already done; skipping.'
else
    info '==> Level 1: unpacking the package'
    unpack_hyperos
    : > "$destination/.stamps/package.done"
fi

if [[ -f $destination/.stamps/partitions.done ]]; then
    info 'Level 2 (super partitions) already done; skipping.'
else
    info '==> Level 2: splitting the super partitions'
    super="$destination/package/images/super.img"
    split_super "$super"
    : > "$destination/.stamps/partitions.done"
fi

print_partitions() {
info 'Partitions (name, filesystem, bytes):'
while IFS=$'\t' read -r part type bytes; do
    printf '  %-28s %-13s %s\n' "$part" "$type" "$(hyos_human_bytes "$bytes")" >&2
done < "$destination/partitions/filesystems.txt"
}
if [[ -n ${HYOS_RUN_LOG:-} ]]; then print_partitions >> "$HYOS_RUN_LOG" 2>&1; else print_partitions; fi
if [[ $skip_fs == true ]]; then
    info 'Level 3 (partition contents) skipped by --skip-filesystems.'
else
    info '==> Level 3: unpacking the partition contents'
    "$ROOT/scripts/unpack_partitions.sh" "$destination"
    finalize_extraction
fi
record_extraction
printf '%s\n' "$destination"
