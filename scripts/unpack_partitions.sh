#!/usr/bin/env bash
# Copyright (c) 2025 Salvo Giangreco
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Derived from EXTRACT_OS_PARTITIONS and GET_IMAGE_FILE_SYSTEM in scripts/extract_fw.sh
# from UN1CA (https://github.com/salvogiangri/UN1CA), in the version used by the fork
# At30c/ShitStockModOrSomething. This file keeps the author and license of the
# original. HyOS990 adaptations (2026):
#   - no sudo: the original mounts with "sudo mount" (ext4) and "sudo fuse.erofs";
#     here the mount is FUSE as a regular user, with fuse2fs -o ro,fakeroot (ext4)
#     and erofsfuse (EROFS), unmounted with fusermount3 -u. So the build runs without
#     a password (e.g. from automation); sudo only in the deps stage of the first run;
#   - copy as user (cp -dR --preserve=mode,timestamps,links), without chown;
#     owners, modes, contexts and capabilities are recorded in the config files;
#   - input: partitions already split into <version>/partitions/ by extractor.sh;
#     output: <version>/fs/<partition>/ and <version>/config/{fs_config,file_context}-<partition>;
#   - slot suffix (_a) removed from the partition name; empty slots ignored;
#   - fs_config and file_context in a single pass (find -printf and getfattr -R),
#     instead of one process per file; sorting with LC_ALL=C;
#   - real capabilities read from security.capability (the original hardcoded 0x0 and
#     adjusted run-as and simpleperf_app_runner by hand; that TODO is resolved);
#   - unmount guaranteed on error; progress bar on copy; stamp per partition;
#   - commands without eval; HyOS990 messages.
#
# Usage: scripts/unpack_partitions.sh <extracted version directory>

set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/progress.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
LOG() { printf '%s\n' "$*" >&2; }

[[ $# -eq 1 ]] || fail 'Usage: scripts/unpack_partitions.sh <extracted version directory>'
VERSION_DIR=$(readlink -f -- "$1")
PARTITIONS_DIR="$VERSION_DIR/partitions"
FS_DIR="$VERSION_DIR/fs"
CONFIG_DIR="$VERSION_DIR/config"
[[ -f $PARTITIONS_DIR/filesystems.txt ]] || fail "Partitions not found: $PARTITIONS_DIR (run levels 1 and 2 first)."

TMP_DIR=''
cleanup() {
    if [[ -n $TMP_DIR ]]; then
        mountpoint -q -- "$TMP_DIR" && fusermount3 -u -- "$TMP_DIR"
        rmdir -- "$TMP_DIR" 2>/dev/null || true
    fi
}
trap cleanup EXIT

# Removes a copied tree even with directories without write permission (e.g. 0555).
REMOVE_TREE() {
    [[ -e $1 ]] || return 0
    chmod -R u+rwX -- "$1" 2>/dev/null || true
    rm -rf -- "$1"
}

# [ Logic from the original extract_fw.sh
# https://android.googlesource.com/platform/external/e2fsprogs/+/refs/tags/android-15.0.0_r1/lib/ext2fs/ext2_fs.h#83
# https://android.googlesource.com/platform/external/f2fs-tools/+/refs/tags/android-15.0.0_r1/include/f2fs_fs.h#395
# https://android.googlesource.com/platform/external/erofs-utils/+/refs/tags/android-15.0.0_r1/include/erofs_fs.h#12
GET_IMAGE_FILE_SYSTEM() {
    if [[ $(od -An -tx1 -j 1080 -N 2 -- "$1" | tr -d ' \n') == 53ef ]]; then
        echo ext4
    elif [[ $(od -An -tx1 -j 1024 -N 4 -- "$1" | tr -d ' \n') == 1020f5f2 ]]; then
        echo f2fs
    elif [[ $(od -An -tx1 -j 1024 -N 4 -- "$1" | tr -d ' \n') == e2e1f5e0 ]]; then
        echo erofs
    fi
}

# Mounts read-only, copies the content and generates fs_config and file_context.
EXTRACT_PARTITION() {
    local image=$1 partition=$2 fs_type=$3 used
    local fs_config="$CONFIG_DIR/fs_config-$partition" file_context="$CONFIG_DIR/file_context-$partition"
    local staging="$FS_DIR/$partition.tmp"
    LOG "- Unpacking $partition ($fs_type)..."
    TMP_DIR=$(mktemp -d)
    case $fs_type in
        # fakeroot: fuse2fs allows reading files restricted to root.
        ext4) fuse2fs -o ro,fakeroot "$image" "$TMP_DIR" >/dev/null ;;
        erofs) erofsfuse "$image" "$TMP_DIR" >/dev/null ;;
        *) fail "Unsupported filesystem: $fs_type ($partition)" ;;
    esac
    mountpoint -q -- "$TMP_DIR" || fail "Failed to mount $partition."
    REMOVE_TREE "$staging"
    # Bar total: space used in the mount; erofsfuse reports 0, so it is summed with du.
    used=$(df -B1 --output=used -- "$TMP_DIR" | tail -n 1 | tr -d ' ')
    if [[ ! $used =~ ^[0-9]+$ ]] || (( used == 0 )); then
        used=$(du -sb --apparent-size -- "$TMP_DIR" 2>/dev/null | cut -f 1 || true)
    fi
    hyos_progress "Copying $partition" "${used:-0}" dir "$staging" -- \
        cp -dR --preserve=mode,timestamps,links -T -- "$TMP_DIR" "$staging"
    REMOVE_TREE "$staging/lost+found"

    LOG "- Generating fs_config and file_context for $partition..."
    mkdir -p -- "$CONFIG_DIR"
    # Path, uid, gid and mode (equivalent to the original stat -c "%n %u %g %a").
    find "$TMP_DIR" -printf '%p %U %G %m\n' > "$fs_config.raw"
    # SELinux contexts and capabilities in one pass each (getfattr -R).
    getfattr -R -h --absolute-names -n security.selinux -- "$TMP_DIR" \
        2>/dev/null > "$file_context.raw" || true
    getfattr -R -h --absolute-names -e hex -n security.capability -- "$TMP_DIR" \
        2>/dev/null > "$fs_config.caps" || true
    WRITE_CONFIGS "$partition" "$fs_config" "$file_context" "$staging"
    rm -f -- "$fs_config.raw" "$file_context.raw" "$fs_config.caps"

    fusermount3 -u -- "$TMP_DIR"
    rmdir -- "$TMP_DIR"
    TMP_DIR=''
    REMOVE_TREE "$FS_DIR/$partition"
    mv -- "$staging" "$FS_DIR/$partition"
}

# Formats the files like the original: paths relative to the partition (or to the root
# on system-as-root), "capabilities=0x..." in fs_config and escaped regex in
# file_context.
# https://source.android.com/docs/core/architecture/partitions/system-as-root
WRITE_CONFIGS() {
    local partition=$1 fs_config=$2 file_context=$3 staging=$4 system_as_root=false
    [[ $partition == system && -d $staging/system ]] && system_as_root=true
    LC_ALL=C awk -v tmp="$TMP_DIR" -v part="$partition" -v sar="$system_as_root" \
        -v caps="$fs_config.caps" '
        function relative(path) {
            path = substr(path, length(tmp) + 1)
            if (sar == "true") { sub(/^\//, "", path); return path }
            return (path == "") ? "" : part path
        }
        BEGIN {
            # security.capability = little-endian vfs_cap_data: magic, permitted
            # (low 32 bits), inheritable, permitted (high 32 bits), inheritable.
            while ((getline line < caps) > 0) {
                if (line ~ /^# file: /) { file = substr(line, 9); continue }
                if (line ~ /^security\.capability=0x/) {
                    hex = substr(line, 23)
                    low = substr(hex, 15, 2) substr(hex, 13, 2) substr(hex, 11, 2) substr(hex, 9, 2)
                    high = (length(hex) >= 40) ? substr(hex, 31, 2) substr(hex, 29, 2) substr(hex, 27, 2) substr(hex, 25, 2) : "00000000"
                    value = high low
                    sub(/^0+/, "", value)
                    capability[file] = "0x" ((value == "") ? "0" : tolower(value))
                }
            }
        }
        {
            mode = $NF; gid = $(NF - 1); uid = $(NF - 2)
            path = $0; sub(/ [^ ]+ [^ ]+ [^ ]+$/, "", path)
            cap = (path in capability) ? capability[path] : "0x0"
            print relative(path) " " uid " " gid " " mode " capabilities=" cap
        }' "$fs_config.raw" | LC_ALL=C sort > "$fs_config"
    LC_ALL=C awk -v tmp="$TMP_DIR" -v part="$partition" -v sar="$system_as_root" '
        /^# file: / { file = substr($0, 9); next }
        /^security\.selinux=/ {
            context = substr($0, 18); gsub(/^"|"$/, "", context)
            path = substr(file, length(tmp) + 1)
            if (sar == "true") { if (path == "") path = "/" }
            else path = "/" part path
            print path " " context
        }' "$file_context.raw" | LC_ALL=C sort |
        sed -e 's|\.|\\.|g' -e 's|+|\\+|g' -e 's|\[|\\[|g' -e 's|\]|\\]|g' -e 's|\*|\\*|g' > "$file_context"
}
# ]

mkdir -p -- "$FS_DIR" "$VERSION_DIR/.stamps"
while IFS=$'\t' read -r file type _; do
    # vazia/desconhecido: names written by extractions made before the translation.
    [[ $type == empty || $type == unknown || $type == vazia || $type == desconhecido ]] && continue
    partition=${file%.img}
    partition=${partition%_a}
    [[ $partition != *_b ]] || continue
    stamp="$VERSION_DIR/.stamps/fs-$partition.done"
    if [[ -f $stamp ]]; then
        LOG "- $partition already unpacked; skipping."
        continue
    fi
    fs_type=$(GET_IMAGE_FILE_SYSTEM "$PARTITIONS_DIR/$file")
    if [[ $fs_type != ext4 && $fs_type != erofs ]]; then
        LOG "- $partition (${fs_type:-unknown}): unsupported filesystem; skipping."
        continue
    fi
    EXTRACT_PARTITION "$PARTITIONS_DIR/$file" "$partition" "$fs_type"
    : > "$stamp"
done < "$PARTITIONS_DIR/filesystems.txt"
LOG "Partition contents in $FS_DIR; fs_config and file_context in $CONFIG_DIR"
