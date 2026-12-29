#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: blobs from other devices' HyperOS ROMs (blobs/<device>/). The repository keeps only the
# recipe: device-blob.conf (device, CN/Global region, HyperOS version, package URL and MD5, vendor
# build and timestamp) and proprietary-files.txt ("<sha256>  <partition path>"). fetch gets the listed
# files into out/blobs/<device>/, checking each SHA-256 (see below). No Xiaomi binary is
# ever committed. By At30c, GPL-3.0-or-later.
#
# Usage: bash scripts/blobs.sh list
#        bash scripts/blobs.sh fetch DEVICE [--local|--remote] [--prune]  get the listed files into
#                                                      out/blobs/DEVICE, checking every SHA-256
#        bash scripts/blobs.sh path DEVICE              print out/blobs/DEVICE (fails if not fetched)
#        bash scripts/blobs.sh id DEVICE                print the recipe hash (module hashes use it)
#        bash scripts/blobs.sh update DEVICE [--extract DIR]  maintainer: rewrite the hashes of the
#                                                      listed paths from an extraction
#        bash scripts/blobs.sh archive DEVICE [--local|--remote]  the whole vendor, odm and dlkm
#                                                      EROFS images of the recipe's ROM, kept in
#                                                      out/blobs-archive and extracted for update
#        bash scripts/blobs.sh scan DEVICE [--local|--remote]  maintainer: "<sha256>  <path>" of every
#                                                      file of the recipe partitions, in
#                                                      out/blobs-scan/DEVICE/VERSION.sha256 (to find
#                                                      the paths and hashes of a new recipe)
# fetch: by default GitHub Actions (.github/workflows/blobs.yml) downloads and extracts the package
# and only the listed files come back (gh CLI, the recipe pushed first); --local downloads and
# extracts on this machine (super.img -> lpunpack -> fsck.erofs, no FUSE). A full local extraction
# in out/extract/hyperos/DEVICE/VERSION is used directly when present. --prune removes the
# downloaded package and the extraction once the blobs are in place.
# In place (29/12/2026): out/blobs/DEVICE holds the current recipe (.ready) and every stored file still
# matches the SHA256SUMS generated when they were stored; otherwise fetch gets them again. A store
# from before has no SHA256SUMS: it is checked once against the recipe list and gets one.
# Samsung recipes (SOURCE=samsung: MODEL, CSC, VERSION as the Samsung server reports it, PACKAGE,
# PARTITIONS): samloader downloads the firmware zip from Samsung (FUS); the AP tar's super.img.lz4
# -> lz4 -> simg2img -> lpunpack -> debugfs (ext4) or fsck.erofs gives the partitions. Their
# proprietary-files.txt paths are image paths (system/system/lib64/... in a system-as-root image).
# No archive mode for them.
#        bash scripts/blobs.sh firmware DEVICE [--local|--remote]  Samsung recipes: the files of
#                                                      FIRMWARE_FILES (TAR:FILE, e.g. BL:up_param.bin,
#                                                      a .lz4 member decompressed) from the firmware
#                                                      tars, in out/blobs-firmware/DEVICE/VERSION/
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
fail() { echo "Error: $*" >&2; exit 1; }
usage() { sed -n '09,36s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; }

action=${1:-}; shift || true
device='' prune=false extract='' mode=remote archive_out=''
# Inside the workflow itself the fetch is local.
[[ ${GITHUB_ACTIONS:-} != true ]] || mode=local
while (( $# )); do
    case $1 in
        --prune) prune=true; shift ;;
        --local) mode=local; shift ;;
        --remote) mode=remote; shift ;;
        --extract) extract=${2:?--extract needs a directory}; shift 2 ;;
        --out) archive_out=${2:?--out needs a directory}; shift 2 ;;
        --help|-h) usage; exit 0 ;;
        -*) fail "unknown option: $1" ;;
        *) [[ -z $device ]] || fail "unexpected argument: $1"; device=$1; shift ;;
    esac
done

blobs_dir=${HYOS_BLOBS_DIR:-"$root/blobs"}   # HYOS_BLOBS_DIR: tests only
out_base="$HYOS_OUT_DIR/blobs"
# Xiaomi serves the same packages from several hosts (same path). cdnorg is in China and gave a
# US Actions runner about 0.6 MB/s (10 GB never finished in 90 min); the Singapore Aliyun bucket
# also has them. Before a download every host is probed with an 8 MiB range and the fastest one
# is used; the MD5 still checks the package. A recipe may add hosts with MIRRORS="host ...".
xiaomi_hosts=(bkt-sgp-miui-ota-update-alisgp.oss-ap-southeast-1.aliyuncs.com cdnorg.d.miui.com bigota.d.miui.com)

# load DEVICE: reads blobs/DEVICE/device-blob.conf into CONF[] (KEY=value lines, not executed).
declare -A CONF=()
load() {
    local conf="$blobs_dir/$1/device-blob.conf" line key value n=0
    [[ $1 =~ ^[a-z0-9]+(_[a-z0-9]+)*$ ]] || fail "invalid blob device name: $1"
    [[ -f $conf ]] || fail "no blob recipe: blobs/$1/device-blob.conf"
    [[ -f $blobs_dir/$1/proprietary-files.txt ]] || fail "no file list: blobs/$1/proprietary-files.txt"
    CONF=()
    while IFS= read -r line || [[ -n $line ]]; do
        n=$((n + 1))
        [[ -z ${line//[[:space:]]/} || $line == \#* ]] && continue
        [[ $line =~ ^([A-Z][A-Z0-9_]*)=(.*)$ ]] || fail "$conf:$n: expected KEY=value"
        key=${BASH_REMATCH[1]} value=${BASH_REMATCH[2]}
        CONF[$key]=$value
    done < "$conf"
    if [[ ${CONF[SOURCE]:-xiaomi} == samsung ]]; then
        for key in DEVICE MODEL CSC VERSION ANDROID PACKAGE PARTITIONS; do
            [[ -n ${CONF[$key]:-} ]] || fail "$conf: $key is required"
        done
        [[ ${CONF[DEVICE]} == "$1" ]] || fail "$conf: DEVICE=${CONF[DEVICE]} does not match the directory"
        [[ ${CONF[MODEL]} =~ ^SM-[A-Z0-9]+$ ]] || fail "$conf: MODEL must be a Samsung model (SM-…)"
        [[ ${CONF[CSC]} =~ ^[A-Z0-9]{3}$ ]] || fail "$conf: CSC must be a three-letter Samsung region"
        [[ ${CONF[VERSION]} =~ ^[A-Z0-9]+(/[A-Z0-9]*){2,3}$ ]] ||
            fail "$conf: VERSION must be PDA/CSC/MODEM[/BOOTLOADER] as the Samsung server reports it"
        [[ ${CONF[PACKAGE]} =~ ^[A-Za-z0-9_.-]+\.zip$ ]] || fail "$conf: PACKAGE must be the firmware zip name"
        local f
        for f in ${CONF[FIRMWARE_FILES]:-}; do
            [[ $f =~ ^(BL|AP|CP|CSC):[A-Za-z0-9_.-]+$ ]] || fail "$conf: FIRMWARE_FILES entries are TAR:FILE (BL, AP, CP or CSC): $f"
        done
        CONF[RELEASE]=${CONF[VERSION]%%/*}
        return
    fi
    [[ ${CONF[SOURCE]:-xiaomi} == xiaomi ]] || fail "$conf: SOURCE must be xiaomi (default) or samsung"
    for key in DEVICE REGION REGION_SUFFIX METHOD HYPEROS ANDROID PACKAGE URL MD5; do
        [[ -n ${CONF[$key]:-} ]] || fail "$conf: $key is required"
    done
    CONF[RELEASE]=${CONF[HYPEROS]}
    [[ ${CONF[DEVICE]} == "$1" ]] || fail "$conf: DEVICE=${CONF[DEVICE]} does not match the directory"
    [[ ${CONF[REGION]} == CN || ${CONF[REGION]} == Global ]] || fail "$conf: REGION must be CN or Global"
    [[ ${CONF[METHOD]} == Fastboot ]] || fail "$conf: only Fastboot packages are supported"
    [[ ${CONF[HYPEROS]} =~ ^OS[A-Za-z0-9.]+$ && ${CONF[HYPEROS]} == *"${CONF[REGION_SUFFIX]}" ]] ||
        fail "$conf: HYPEROS must be an OS… version ending in REGION_SUFFIX"
    [[ ${CONF[MD5]} =~ ^[a-f0-9]{32}$ ]] || fail "$conf: MD5 must be 32 lowercase hex digits"
    [[ ${CONF[URL]} == https://*/"${CONF[PACKAGE]}" ]] || fail "$conf: URL must be HTTPS and end in PACKAGE"
    [[ -z ${CONF[TIMESTAMP]:-} || ${CONF[TIMESTAMP]} =~ ^[0-9]+$ ]] || fail "$conf: TIMESTAMP must be a Unix time"
}
# Recipe identity: the conf and the list. A change in either refetches and redoes the modules.
# FIRMWARE_FILES (the firmware action) does not change the listed files, so it is left out.
recipe_id() {
    { grep -v '^FIRMWARE_FILES=' -- "$blobs_dir/$1/device-blob.conf" || true; cat -- "$blobs_dir/$1/proprietary-files.txt"; } |
        sha256sum | cut -c1-64
}
# The list without comments: "<sha256>  <path>" lines (fetch refuses a path without a hash).
entries() { grep -vE '^[[:space:]]*(#|$)' -- "$blobs_dir/$1/proprietary-files.txt" || true; }
check_paths() { # the paths stay inside the partitions of the recipe
    local line path
    while IFS= read -r line; do
        path=${line#*  }; [[ $line == *'  '* ]] || path=$line
        [[ $path =~ ^[a-z_]+/[^[:space:]]+$ && $path != *..* ]] || fail "blobs/$1/proprietary-files.txt: invalid path: $path"
        [[ " ${CONF[PARTITIONS]:-vendor odm} " == *" ${path%%/*} "* ]] ||
            fail "blobs/$1/proprietary-files.txt: $path is outside PARTITIONS (${CONF[PARTITIONS]:-vendor odm})"
    done < <(entries "$1")
}
# sums DIR DEVICE: the SHA-256 of the listed files stored in DIR, generated (sha256sum format).
sums() { (cd -- "$1" && entries "$2" | sed 's/^[0-9a-f]\{64\}  //' | tr '\n' '\0' | xargs -0 -r sha256sum --); }
# ready DEVICE: the current recipe is in place and its stored files match their SHA256SUMS.
ready() {
    local d=$out_base/$1
    [[ -f $d/.ready && $(< "$d/.ready") == "$(recipe_id "$1")" ]] || return 1
    if [[ ! -f $d/SHA256SUMS ]]; then
        (cd -- "$d" && entries "$1" | sha256sum --quiet -c -) > /dev/null 2>&1 || return 1
        sums "$d" "$1" > "$d/.SHA256SUMS.tmp" && mv -- "$d/.SHA256SUMS.tmp" "$d/SHA256SUMS"
    fi
    (cd -- "$d" && sha256sum --quiet -c SHA256SUMS) > /dev/null 2>&1
}
samsung() { [[ ${CONF[SOURCE]:-xiaomi} == samsung ]]; }
extraction() {
    local kind=hyperos; samsung && kind=samsung
    printf '%s/extract/%s/%s/%s' "$HYOS_OUT_DIR" "$kind" "${CONF[DEVICE]}" "${CONF[RELEASE]}"
}

# install_from FS ORIGIN: copies the listed files from FS (a tree with the partitions as top
# directories), checks every SHA-256 against the list and moves the result into out/blobs/DEVICE.
install_from() {
    local src=$1 origin=$2 tmp line path
    tmp=$(mktemp -d "$out_base/.$device.XXXXXX")
    while IFS= read -r line; do
        path=${line#*  }
        [[ -f $src/$path ]] || { rm -rf -- "${tmp:?}"; fail "$path is not in $origin ($src)"; }
        mkdir -p "$tmp/${path%/*}"
        cp -- "$src/$path" "$tmp/$path"
    done < <(entries "$device")
    entries "$device" > "$tmp/.sha256"
    (cd -- "$tmp" && sha256sum --quiet -c .sha256 >&2) || {
        rm -rf -- "${tmp:?}"; fail "blob hashes from $origin do not match blobs/$device/proprietary-files.txt"
    }
    rm -f -- "$tmp/.sha256"
    sums "$tmp" "$device" > "$tmp/SHA256SUMS"
    cp -- "$blobs_dir/$device/device-blob.conf" "$tmp/device-blob.conf"
    printf '%s\n' "$origin" > "$tmp/ORIGIN.txt"
    recipe_id "$device" > "$tmp/.ready"
    [[ ! -e $out_base/$device ]] || rm -rf -- "${out_base:?}/${device:?}"
    mv -- "$tmp" "$out_base/$device"
    printf 'Blobs of %s in place: %s (%d files, %s; from %s)\n' "$device" "$out_base/$device" \
        "$(entries "$device" | wc -l)" "$(du -sh "$out_base/$device" | cut -f1)" "$origin" >&2
}

# pick_urls: the recipe URL on every host that answers (see xiaomi_hosts), fastest first.
pick_urls() {
    local path=${CONF[URL]#https://*/} host url speed hosts list=''
    hosts=("${CONF[URL]#https://}"); hosts=("${hosts[0]%%/*}" ${CONF[MIRRORS]:-} "${xiaomi_hosts[@]}")
    for host in $(printf '%s\n' "${hosts[@]}" | awk '!seen[$0]++'); do
        url="https://$host/$path"
        speed=$(curl -sfL -r 0-8388607 -o /dev/null -m 20 -w '%{speed_download}' -- "$url" 2>/dev/null) || speed=0
        speed=${speed%.*}
        echo "  $host: $((speed / 1024)) KiB/s" >&2
        (( speed > 0 )) && list+="$speed $url"$'\n'
    done
    [[ -n $list ]] || list="1 ${CONF[URL]}"$'\n'
    printf '%s' "$list" | sort -rn | cut -d' ' -f2
}

# local_fetch: downloads the package (scripts/downloader.sh with a one-entry catalog made from the
# recipe: resume and MD5 check; the version stays reachable after the official catalog drops it)
# and extracts only the recipe partitions, without FUSE or the full extraction: super.img ->
# simg2img (if sparse) -> lpunpack -p <partition>[_a] -> fsck.erofs --extract (as
# scripts/lpa_global.sh). The work directory is deleted at the end; the package stays unless --prune.
local_fetch() {
    local origin
    extract_parts
    if samsung; then origin="${CONF[MODEL]} ${CONF[CSC]} ${CONF[VERSION]} (Samsung server, samloader)"
    else origin="${CONF[PACKAGE]} (MD5 ${CONF[MD5]})"; fi
    install_from "$work/fs" "$origin, extracted on this machine"
    rm -rf -- "${work:?}"; trap - EXIT
}

# extract_parts: the recipe partitions extracted into $work/fs/<partition> ($work is removed on
# exit): the package downloaded (download_package, or samsung_download), its super unpacked and
# every partition of PARTITIONS lpunpacked and extracted (extract_image).
extract_parts() {
    local p img
    if samsung; then
        hyos_check_dependencies blobs-samsung fetch
        samsung_download
    else
        hyos_check_dependencies blobs fetch
        download_package
    fi
    work=$(mktemp -d "$out_base/.$device.work.XXXXXX")
    trap 'rm -rf -- "${work:?}"' EXIT
    if samsung; then samsung_unpack_super; else unpack_super; fi
    mkdir -p "$work/part" "$work/fs"
    for p in ${CONF[PARTITIONS]:-vendor odm}; do
        img=$(partition_image "$p") || fail "$p missing from the super."
        echo "- Extracting $p..." >&2
        extract_image "$img" "$work/fs/$p" || fail "$p is not a readable EROFS or ext4 image."
        rm -f -- "$img"
    done
    rm -f -- "$raw"
}

# extract_image IMG DIR: every file of an EROFS (fsck.erofs) or, in Samsung firmware, ext4 (debugfs
# rdump, no mount; its "Operation not permitted while changing ownership" notes are dropped) image.
extract_image() {
    local img=$1 dir=$2
    mkdir -p -- "$dir"
    if [[ $(od -An -tx1 -j 1024 -N4 -- "$img" | tr -d ' \n') == e2e1f5e0 ]]; then
        fsck.erofs --extract="$dir" --no-preserve "$img" > /dev/null
    elif [[ $(od -An -tx1 -j 1080 -N2 -- "$img" | tr -d ' \n') == 53ef ]] && samsung; then
        debugfs -R "rdump / $dir" "$img" 2>&1 >/dev/null | grep -v 'while changing ownership' >&2 || true
        [[ -n $(find "$dir" -mindepth 1 -maxdepth 1 -print -quit) ]]
    else
        return 1
    fi
}

# samsung_download: the firmware zip of the recipe in out/downloads/samsung/DEVICE ($package), from
# the Samsung server through samloader (MODEL, CSC and the exact VERSION; samloader decrypts it).
# The zip must hold an AP tar; the files themselves are checked by their SHA-256 later.
samsung_download() {
    package="$HYOS_OUT_DIR/downloads/samsung/${CONF[DEVICE]}/${CONF[PACKAGE]}"
    if [[ ! -f $package ]]; then
        mkdir -p -- "${package%/*}"
        echo "- Downloading ${CONF[MODEL]} ${CONF[CSC]} ${CONF[VERSION]} from the Samsung server (samloader)..." >&2
        samloader download -m "${CONF[MODEL]}" -r "${CONF[CSC]}" -v "${CONF[VERSION]}" -o "$package.part" >&2 ||
            fail 'samloader download failed (run again to resume).'
        unzip -Z1 -- "$package.part" | grep -qE '^AP_.*\.tar\.md5$' || fail 'the firmware zip has no AP tar.'
        mv -- "$package.part" "$package"
    fi
}

# samsung_unpack_super: the AP tar's super.img.lz4, decompressed (and unsparsed) into $work ($raw);
# the AP tar is streamed out of the zip, never written. With --prune the zip goes as soon as the
# super is out (the Actions runner's disk).
samsung_unpack_super() {
    local ap super
    ap=$(unzip -Z1 -- "$package" | grep -E '^AP_.*\.tar\.md5$' | head -1)
    echo "- Extracting super.img.lz4 from $ap..." >&2
    # The tar ends with Samsung's MD5 line after the end-of-archive blocks: tar stops before it,
    # unzip may then end on a closed pipe; only tar's status counts.
    { unzip -p -- "$package" "$ap" || true; } | tar -x -C "$work" --no-same-owner super.img.lz4 ||
        fail "super.img.lz4 missing from $ap."
    [[ -s $work/super.img.lz4 ]] || fail "super.img.lz4 missing from $ap."
    [[ $prune != true ]] || rm -f -- "$package"
    echo '- Decompressing the super (lz4)...' >&2
    lz4 -d -q -- "$work/super.img.lz4" "$work/super.img" || fail 'super.img.lz4 does not decompress.'
    rm -f -- "$work/super.img.lz4"
    super="$work/super.img" raw=$super
    if [[ $(od -An -tx1 -N4 -- "$super" | tr -d ' \n') == 3aff26ed ]]; then
        echo '- Converting the sparse super...' >&2
        raw="$work/super.raw.img"
        simg2img "$super" "$raw"
        rm -f -- "$super"
    fi
}

# partition_image NAME: lpunpacks NAME (or NAME_a) of $raw into $work/part and prints the image
# path; fails when the super has neither. The image must be EROFS.
partition_image() {
    local name
    for name in "${1}_a" "$1"; do
        if lpunpack -p "$name" "$raw" "$work/part" >/dev/null 2>&1 && [[ -s $work/part/$name.img ]]; then
            # EROFS; Samsung firmware may also have ext4 (extract_image).
            [[ $(od -An -tx1 -j 1024 -N4 -- "$work/part/$name.img" | tr -d ' \n') == e2e1f5e0 ]] ||
                { samsung && [[ $(od -An -tx1 -j 1080 -N2 -- "$work/part/$name.img" | tr -d ' \n') == 53ef ]]; } ||
                fail "$1 is not EROFS (only EROFS is supported, and ext4 in Samsung firmware)."
            printf '%s\n' "$work/part/$name.img"
            return 0
        fi
    done
    return 1
}

# unpack_super: the package's super.img as a raw image in $work ($raw); with --prune the package
# is deleted as soon as super.img is out (the Actions runner's disk).
unpack_super() {
    local super
    echo "- Extracting super.img from ${package##*/}..." >&2
    tar -xzf "$package" -C "$work" --no-same-owner --wildcards '*/images/super.img' || fail 'super.img missing from the package.'
    super=$(find "$work" -path '*/images/super.img' -type f | head -1)
    [[ -f $super ]] || fail 'super.img not found (packages split into parts are not supported).'
    [[ $prune != true ]] || rm -f -- "$package"
    raw=$super
    if [[ $(od -An -tx1 -N4 -- "$super" | tr -d ' \n') == 3aff26ed ]]; then
        echo '- Converting the sparse super...' >&2
        raw="$work/super.raw.img"
        simg2img "$super" "$raw"
        rm -f -- "$super"
    fi
}

# download_package: the recipe package in out/downloads ($package), MD5 checked.
download_package() {
    local downloads="$HYOS_OUT_DIR/downloads" catalog url urls
    package="$downloads/hyperos/${CONF[DEVICE]}/${CONF[PACKAGE]}"
    if [[ ! -f $package.json || ! -f $package ]]; then
        echo "- Probing the Xiaomi hosts for ${CONF[PACKAGE]}..." >&2
        mapfile -t urls < <(pick_urls); url=${urls[0]}
        # aria2c: 16 connections split over every host that answered. The Xiaomi hosts throttle a
        # single connection after the first megabytes (cdnorg went from 5.8 MB/s in the probe to
        # ~0.6 MB/s on the Actions runner: 64% of 10 GB in 3 h). The downloader then finds the file
        # in place and checks its MD5 (a wrong one fails there).
        if [[ ! -f $package ]]; then
            echo "- Downloading with aria2c from: ${urls[*]#https://}" >&2
            mkdir -p -- "${package%/*}"
            aria2c --max-connection-per-server=16 --split=16 --min-split-size=32M --file-allocation=none \
                --continue=true --max-tries=10 --retry-wait=10 --console-log-level=warn --summary-interval=60 \
                --download-result=hide --dir="${package%/*}" --out="${package##*/}.aria2part" \
                -- "${urls[@]}" >&2 || fail 'aria2c download failed (run again to resume).'
            mv -- "$package.aria2part" "$package"
        fi
        catalog=$(mktemp "$out_base/.catalog.XXXXXX.json")
        jq -n --arg c "${CONF[DEVICE]}" --arg n "${CONF[NAME]:-${CONF[DEVICE]}}" --arg v "${CONF[HYPEROS]}" \
            --arg a "${CONF[ANDROID]}.0" --arg b "${CONF[BRANCH]:-Stable}" --arg m "${CONF[METHOD]}" \
            --arg d "${CONF[DATE]:-}" --arg s "${CONF[SIZE]:-}" --arg l "$url" --arg md5 "${CONF[MD5]}" \
            '[{codename: $c, name: $n, version: $v, android: $a, branch: $b, method: $m, date: $d,
               size: $s, link: $l, md5: $md5}]' > "$catalog"
        bash "$root/scripts/downloader.sh" hyperos download --catalog "$catalog" --device "${CONF[DEVICE]}" \
            --region "${CONF[REGION_SUFFIX]}" --method "${CONF[METHOD]}" --version "${CONF[HYPEROS]}" \
            --branch "${CONF[BRANCH]:-Stable}" --output "$downloads" >&2 || { rm -f -- "$catalog"; fail 'download failed.'; }
        rm -f -- "$catalog"
    fi
    [[ -f $package ]] || fail "package not downloaded: $package"
}

# The archive: the whole vendor-side partitions of the recipe's ROM as their EROFS images
# (everything kept: modes, owners, SELinux contexts), for analysis and for update. Its identity is
# device-blob.conf alone (the file list does not change the images).
archive_parts="vendor odm vendor_dlkm odm_dlkm"   # vendor and odm are required, the dlkm ones optional
conf_id() { sha256sum < "$blobs_dir/$1/device-blob.conf" | cut -c1-64; }
archive_dir() { printf '%s/blobs-archive/%s/%s' "$HYOS_OUT_DIR" "${CONF[DEVICE]}" "${CONF[HYPEROS]}"; }
scan_file() { printf '%s/blobs-scan/%s/%s.sha256' "$HYOS_OUT_DIR" "${CONF[DEVICE]}" "${CONF[RELEASE]}"; }

# local_scan FILE: every regular file of the recipe partitions as "<sha256>  <partition path>" (the
# proprietary-files.txt format), sorted, into FILE. Its identity is device-blob.conf alone.
local_scan() {
    local dest=$1
    extract_parts
    mkdir -p "${dest%/*}"
    (cd -- "$work/fs" && find . -type f -printf '%P\0' | LC_ALL=C sort -z | xargs -0 -r sha256sum --) > "$dest.tmp"
    mv -- "$dest.tmp" "$dest"
    printf 'Scan of %s %s: %d files of %s in %s\n' "$device" "${CONF[RELEASE]}" "$(wc -l < "$dest")" \
        "${CONF[PARTITIONS]:-vendor odm}" "$dest" >&2
    rm -rf -- "${work:?}"; trap - EXIT
}

# remote_scan: the same on the runner; only the listing comes back, into scan_file.
remote_scan() {
    local id remote_id dest
    remote_setup
    id=$(conf_id "$device")
    remote_id=$(gh api -H 'Accept: application/vnd.github.raw' "repos/$repo/contents/blobs/$device/device-blob.conf?ref=$ref" 2>/dev/null |
        sha256sum | cut -c1-64)
    [[ $remote_id == "$id" ]] || fail "blobs/$device/device-blob.conf on $repo@$ref differs from the local one: push it first (or use --local)."
    remote_run scan "$id" "blobs-$device-scan-${id:0:16}"
    dest=$(scan_file)
    mkdir -p "${dest%/*}"
    [[ -f $tmpd/scan.sha256 ]] || fail "the scan artifact has no scan.sha256."
    mv -- "$tmpd/scan.sha256" "$dest"
    rm -rf -- "${tmpd:?}"; trap - EXIT
    printf 'Scan of %s %s: %d files in %s\n' "$device" "${CONF[RELEASE]}" "$(wc -l < "$dest")" "$dest" >&2
}

# local_archive DIR: the partition images into DIR with SHA256SUMS (the runner, or --local).
local_archive() {
    hyos_check_dependencies blobs fetch
    local dest=$1 p img
    download_package
    work=$(mktemp -d "$out_base/.$device.work.XXXXXX")
    trap 'rm -rf -- "${work:?}"' EXIT
    unpack_super
    mkdir -p "$work/part" "$dest"
    for p in $archive_parts; do
        if ! img=$(partition_image "$p"); then
            [[ $p == *_dlkm ]] || fail "$p missing from the super."
            echo "- $p: not in the super, skipped" >&2
            continue
        fi
        mv -- "$img" "$dest/$p.img"
        echo "- $p.img: $(du -h "$dest/$p.img" | cut -f1)" >&2
    done
    rm -f -- "$raw"
    (cd -- "$dest" && sha256sum -- *.img > SHA256SUMS)
    cp -- "$blobs_dir/$device/device-blob.conf" "$dest/device-blob.conf"
    rm -rf -- "${work:?}"; trap - EXIT
}

# extract_archive DIR: checks DIR/SHA256SUMS and extracts every image into the full local
# extraction (out/extract/hyperos/DEVICE/VERSION/fs/<partition>), which fetch and update use.
extract_archive() {
    local dir=$1 x img p
    (cd -- "$dir" && sha256sum --quiet -c SHA256SUMS >&2) || fail "archive images in $dir do not match SHA256SUMS."
    x="$(extraction)/fs"
    mkdir -p "$x"
    for img in "$dir"/*.img; do
        p=${img##*/}; p=${p%.img}
        echo "- Extracting $p into $x/$p..." >&2
        rm -rf -- "${x:?}/${p:?}"
        fsck.erofs --extract="$x/$p" --no-preserve "$img" > /dev/null || fail "$p.img is not a readable EROFS."
    done
    printf 'Archive of %s %s: images in %s, extracted in %s (%s)\n' "$device" "${CONF[HYPEROS]}" "$dir" "$x" \
        "$(du -sh "$x" | cut -f1)" >&2
}

# remote_fetch: the same on a GitHub Actions runner (.github/workflows/blobs.yml), so the package
# (10 GB for rodin) is never downloaded on this PC; only the listed files (an artifact) come back.
# The workflow checks out HYOS_BLOBS_REF (default main) of HYOS_BLOBS_REPO (default: the origin
# remote), so the recipe must be pushed first: it is compared with the local one before starting.
# An artifact of an earlier run with the same recipe (not expired) is reused.
remote_fetch() {
    local id remote_id
    remote_setup
    id=$(recipe_id "$device")
    remote_id=$( { gh api -H 'Accept: application/vnd.github.raw' "repos/$repo/contents/blobs/$device/device-blob.conf?ref=$ref" |
        { grep -v '^FIRMWARE_FILES=' || true; } &&
        gh api -H 'Accept: application/vnd.github.raw' "repos/$repo/contents/blobs/$device/proprietary-files.txt?ref=$ref"; } 2>/dev/null |
        sha256sum | cut -c1-64)
    [[ $remote_id == "$id" ]] || fail "blobs/$device on $repo@$ref differs from the local recipe: push it first (or use --local)."
    remote_run fetch "$id" "blobs-$device-${id:0:16}"
    install_from "$tmpd" "GitHub Actions run $run of $repo (artifact blobs-$device-${id:0:16})"
    rm -rf -- "${tmpd:?}"; trap - EXIT
}

# remote_archive: the archive (local_archive) made on the runner; the images come back as an
# artifact into archive_dir and are extracted there (extract_archive).
remote_archive() {
    local id remote_id dest
    remote_setup
    id=$(conf_id "$device")
    remote_id=$(gh api -H 'Accept: application/vnd.github.raw' "repos/$repo/contents/blobs/$device/device-blob.conf?ref=$ref" 2>/dev/null |
        sha256sum | cut -c1-64)
    [[ $remote_id == "$id" ]] || fail "blobs/$device/device-blob.conf on $repo@$ref differs from the local one: push it first (or use --local)."
    remote_run archive "$id" "blobs-$device-archive-${id:0:16}"
    dest=$(archive_dir)
    rm -rf -- "${dest:?}"; mkdir -p "${dest%/*}"
    mv -- "$tmpd" "$dest"; trap - EXIT
    extract_archive "$dest"
}

# firmware_dir: where the firmware files of a Samsung recipe go (FIRMWARE_FILES).
firmware_dir() { printf '%s/blobs-firmware/%s/%s' "$HYOS_OUT_DIR" "${CONF[DEVICE]}" "${CONF[RELEASE]}"; }

# local_firmware DIR: the FIRMWARE_FILES of the recipe (TAR:FILE, e.g. BL:up_param.bin) streamed out of
# the firmware tars in the zip (a FILE.lz4 member is decompressed) into DIR, with SHA256SUMS. The
# zip comes from samloader (samsung_download); --prune deletes it afterwards.
local_firmware() {
    local dest=$1 entry tarname file member tmp
    [[ -n ${CONF[FIRMWARE_FILES]:-} ]] || fail "blobs/$device/device-blob.conf has no FIRMWARE_FILES."
    hyos_check_dependencies blobs-samsung fetch
    samsung_download
    tmp=$(mktemp -d "$out_base/.$device.firmware.XXXXXX")
    trap 'rm -rf -- "${tmp:?}"' EXIT
    for entry in ${CONF[FIRMWARE_FILES]}; do
        tarname=${entry%%:*} file=${entry#*:}
        member=$(unzip -Z1 -- "$package" | grep -E "^${tarname}_.*\.tar\.md5$" | head -1)
        [[ -n $member ]] || fail "the firmware zip has no $tarname tar."
        echo "- Extracting $file from $member..." >&2
        # As for the AP tar: Samsung's MD5 line follows the end-of-archive blocks; only tar's status counts.
        { unzip -p -- "$package" "$member" || true; } | tar -x -C "$tmp" --no-same-owner --wildcards "$file" "$file.lz4" 2>/dev/null || true
        if [[ ! -s $tmp/$file && -s $tmp/$file.lz4 ]]; then
            lz4 -d -q -- "$tmp/$file.lz4" "$tmp/$file" || fail "$file.lz4 does not decompress."
            rm -f -- "$tmp/$file.lz4"
        fi
        [[ -s $tmp/$file ]] || fail "$file missing from $member."
    done
    [[ $prune != true ]] || rm -f -- "$package"
    (cd -- "$tmp" && sha256sum -- * > SHA256SUMS)
    printf 'origin=%s %s %s (Samsung server, samloader)\npackage=%s\n' "${CONF[MODEL]}" "${CONF[CSC]}" "${CONF[VERSION]}" \
        "${CONF[PACKAGE]}" > "$tmp/ORIGIN.txt"
    rm -rf -- "${dest:?}"; mkdir -p -- "${dest%/*}"
    mv -- "$tmp" "$dest"; trap - EXIT
    echo "Firmware files of $device in $dest:" >&2
    cat -- "$dest/SHA256SUMS" >&2
}

# remote_firmware: the same on the runner (.github/workflows/blobs.yml, mode firmware); only the
# files come back (the 7 GB firmware is never downloaded on this PC).
remote_firmware() {
    local id remote_id dest
    remote_setup
    id=$(conf_id "$device")
    remote_id=$(gh api -H 'Accept: application/vnd.github.raw' "repos/$repo/contents/blobs/$device/device-blob.conf?ref=$ref" 2>/dev/null |
        sha256sum | cut -c1-64)
    [[ $remote_id == "$id" ]] || fail "blobs/$device/device-blob.conf on $repo@$ref differs from the local one: push it first (or use --local)."
    remote_run firmware "$id" "blobs-$device-firmware-${id:0:16}"
    dest=$(firmware_dir)
    rm -rf -- "${dest:?}"; mkdir -p "${dest%/*}"
    mv -- "$tmpd" "$dest"; trap - EXIT
    (cd -- "$dest" && sha256sum --quiet -c SHA256SUMS) || fail "the firmware files of run $run do not match their SHA256SUMS."
    echo "Firmware files of $device in $dest:" >&2
    cat -- "$dest/SHA256SUMS" >&2
}

remote_setup() {
    hyos_check_dependencies blobs-remote fetch
    repo=${HYOS_BLOBS_REPO:-$(git -C "$root" remote get-url origin 2>/dev/null | sed -nE 's#^(https://github\.com/|git@github\.com:)([^/]+/[^/.]+)(\.git)?$#\2#p')}
    [[ -n $repo ]] || fail 'GitHub repository unknown: set HYOS_BLOBS_REPO=owner/name (or use --local).'
    ref=${HYOS_BLOBS_REF:-main}
    gh auth status >/dev/null 2>&1 || fail 'gh is not logged in (gh auth login), or use --local.'
}

# remote_run MODE ID ARTIFACT: reuses an unexpired ARTIFACT or starts the workflow in MODE (fetch
# or archive) for recipe/conf ID and waits; the artifact ends up in $tmpd (removed on exit).
remote_run() {
    local mode=$1 id=$2 name=$3 nonce tries
    run=$(gh api "repos/$repo/actions/artifacts?name=$name&per_page=20" \
        --jq '[.artifacts[] | select(.expired == false)] | sort_by(.created_at) | last | .workflow_run.id // empty' 2>/dev/null || true)
    if [[ -n $run ]]; then
        echo "- Reusing the artifact $name of run $run ($repo)." >&2
    else
        nonce="$(date -u +%Y%m%dT%H%M%SZ)-$RANDOM"
        echo "- Starting the blobs workflow on $repo@$ref for $device (tag $nonce)..." >&2
        gh workflow run blobs.yml -R "$repo" --ref "$ref" -f device="$device" -f recipe="$id" -f mode="$mode" \
            -f nonce="$nonce" >&2 ||
            fail 'could not start .github/workflows/blobs.yml (is it on the default branch?).'
        for (( tries = 0; tries < 30; tries++ )); do
            run=$(gh run list -R "$repo" --workflow blobs.yml --limit 20 --json databaseId,displayTitle \
                --jq ".[] | select(.displayTitle | contains(\"$nonce\")) | .databaseId" 2>/dev/null | head -1)
            [[ -z $run ]] || break
            sleep 4
        done
        [[ -n $run ]] || fail 'the workflow run did not show up.'
        echo "- Run $run: https://github.com/$repo/actions/runs/$run (download, extraction and upload on the runner)" >&2
        gh run watch "$run" -R "$repo" --exit-status --interval 30 > /dev/null || {
            gh run view "$run" -R "$repo" --log-failed 2>/dev/null | tail -n 30 >&2
            fail "workflow run $run failed."
        }
    fi
    tmpd=$(mktemp -d "$out_base/.$device.artifact.XXXXXX")
    trap 'rm -rf -- "${tmpd:?}"' EXIT
    gh run download "$run" -R "$repo" -n "$name" -D "$tmpd" >&2 || fail "could not download the artifact $name of run $run."
}

case $action in
list)
    for conf in "$blobs_dir"/*/device-blob.conf; do
        [[ -f $conf ]] || continue
        d=${conf%/*}; d=${d##*/}
        load "$d"
        state='not fetched'; ready "$d" && state="fetched ($out_base/$d)"
        printf '%s: %s, %s %s (%s), %d files, used by %s; %s\n' "$d" "${CONF[NAME]:-?}" "${CONF[REGION]:-${CONF[CSC]:-?}}" \
            "${CONF[RELEASE]}" "vendor ${CONF[VENDOR_BUILD]:-${CONF[RELEASE]}}" "$(entries "$d" | wc -l)" "${CONF[USED_BY]:-?}" "$state"
    done ;;
id)
    [[ -n $device ]] || fail 'id needs a DEVICE'
    load "$device"; recipe_id "$device" ;;
conf-id)   # the archive identity (device-blob.conf alone)
    [[ -n $device ]] || fail 'conf-id needs a DEVICE'
    load "$device"; conf_id "$device" ;;
path)
    [[ -n $device ]] || fail 'path needs a DEVICE'
    load "$device"
    ready "$device" || fail "blobs of $device not fetched or outdated: run bash scripts/blobs.sh fetch $device"
    printf '%s\n' "$out_base/$device" ;;
fetch)
    [[ -n $device ]] || fail 'fetch needs a DEVICE'
    load "$device"; check_paths "$device"
    if entries "$device" | grep -qvE '^[a-f0-9]{64}  '; then
        fail "blobs/$device/proprietary-files.txt has paths without a hash: run bash scripts/blobs.sh update $device"
    fi
    mkdir -p "$out_base"
    exec 9> "$out_base/.$device.lock"
    flock 9
    if ready "$device"; then
        echo "Blobs of $device already in place (SHA-256 checked): $out_base/$device" >&2
    else
        # Where the files come from: a full local extraction (kept from earlier work) needs no
        # download; otherwise GitHub Actions (default, nothing big downloaded on this PC) or, with
        # --local or inside the workflow itself, the light local path.
        full="$(extraction)/fs"
        if [[ -d $full/${CONF[PARTITIONS]%% *} ]]; then
            install_from "$full" "local extraction $(extraction)"
        elif [[ $mode == remote ]]; then
            remote_fetch
        else
            local_fetch
        fi
    fi
    if [[ $prune == true ]]; then
        x=$(extraction)
        [[ ! -d $x ]] || rm -rf -- "${x:?}"
        if samsung; then rm -f -- "$HYOS_OUT_DIR/downloads/samsung/${CONF[DEVICE]:?}/${CONF[PACKAGE]:?}"{,.part}
        else rm -f -- "$HYOS_OUT_DIR/downloads/hyperos/${CONF[DEVICE]:?}/${CONF[PACKAGE]:?}"{,.json,.lock}; fi
        echo "Pruned the ${CONF[DEVICE]} package and extraction." >&2
    fi ;;
archive)
    # --out DIR (the workflow): only make the images there; otherwise get them (runner by default,
    # --local here) into out/blobs-archive and extract them into the full local extraction.
    [[ -n $device ]] || fail 'archive needs a DEVICE'
    load "$device"
    samsung && fail "archive is not available for the Samsung recipe $device (use fetch or scan)."
    mkdir -p "$out_base"
    exec 9> "$out_base/.$device.lock"
    flock 9
    if [[ -n $archive_out ]]; then
        local_archive "$archive_out"
    elif [[ $mode == remote ]]; then
        remote_archive
    else
        local_archive "$(archive_dir)"
        extract_archive "$(archive_dir)"
    fi ;;
scan)
    # --out DIR (the workflow): the listing as DIR/scan.sha256; otherwise into scan_file (runner by
    # default, --local here).
    [[ -n $device ]] || fail 'scan needs a DEVICE'
    load "$device"
    mkdir -p "$out_base"
    exec 9> "$out_base/.$device.lock"
    flock 9
    if [[ -n $archive_out ]]; then
        local_scan "$archive_out/scan.sha256"
    elif [[ $mode == remote ]]; then
        remote_scan
    else
        local_scan "$(scan_file)"
    fi ;;
firmware)
    # --out DIR (the workflow): the files into DIR; otherwise into firmware_dir (runner by default,
    # --local here). Samsung recipes with FIRMWARE_FILES only.
    [[ -n $device ]] || fail 'firmware needs a DEVICE'
    load "$device"
    samsung || fail "firmware is only for Samsung recipes ($device is not one)."
    mkdir -p "$out_base"
    exec 9> "$out_base/.$device.lock"
    flock 9
    if [[ -n $archive_out ]]; then
        local_firmware "$archive_out"
    elif [[ $mode == remote ]]; then
        remote_firmware
    else
        local_firmware "$(firmware_dir)"
    fi ;;
update)
    [[ -n $device ]] || fail 'update needs a DEVICE'
    load "$device"; check_paths "$device"
    src="${extract:-$(extraction)}/fs"
    [[ -d $src ]] || fail "extraction missing: $src (bash scripts/extractor.sh hyperos extract, or --extract DIR)"
    list="$blobs_dir/$device/proprietary-files.txt"
    new=$(mktemp)
    trap 'rm -f -- "$new"' EXIT
    while IFS= read -r line || [[ -n $line ]]; do
        if [[ $line =~ ^[[:space:]]*(#|$) ]]; then printf '%s\n' "$line"; continue; fi
        path=${line#*  }; [[ $line == *'  '* ]] || path=$line
        [[ -f $src/$path ]] || fail "$path not found in $src"
        (cd -- "$src" && sha256sum -- "$path")
    done < "$list" > "$new"
    if cmp -s -- "$new" "$list"; then echo "blobs/$device/proprietary-files.txt unchanged." >&2
    else cp -- "$new" "$list"; echo "blobs/$device/proprietary-files.txt updated; run fetch again." >&2; fi ;;
''|--help|-h) usage ;;
*) fail "unknown action: $action (list, fetch, path, id, conf-id, update, archive, scan, firmware)" ;;
esac
