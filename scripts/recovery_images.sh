#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Creates installation images for TWRP without mounting partitions and without root.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
[[ $# == 3 ]] || fail 'Usage: scripts/recovery_images.sh ZIP auto|USERDATA_SIZE_BYTES DESTINATION'
hyos_check_dependencies recovery-images build
zip_file=$(readlink -f -- "$1")
size=$2
dest=$3
[[ -f $zip_file && ! -b $dest ]] || fail 'ZIP missing or invalid destination.'
payload=$(stat -c %s -- "$zip_file")
# Minimum image with margin for F2FS metadata and reserve, in whole MiB.
if [[ $size == auto ]]; then
    size=$(( ((payload + payload / 4 + 1073741824 + 1048575) / 1048576) * 1048576 ))
fi
[[ $size =~ ^[0-9]{1,15}$ ]] || fail 'USERDATA size must be given in bytes.'
size=$((10#$size))
# Final 20 KiB reserve, same as length=-20480 in the Samsung fstab.
(( size > 1073741824 && size % 4096 == 0 )) || fail 'USERDATA must exceed 1 GiB and be a multiple of 4096.'
(( size - 20480 > payload + payload / 4 + 536870912 )) || fail 'USERDATA too small for the ZIP and the F2FS reserve.'
mkdir -p -- "$dest"
dest=$(readlink -f -- "$dest")
exec {recovery_lock}> "$dest/.recovery.lock"
flock "$recovery_lock"
[[ ! -e $dest/userdata.img && ! -e $dest/cache.img ]] || fail 'The destination already contains images; use an empty directory.'
tmp=$(mktemp -d "$dest/.recovery.XXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
mkdir -p "$tmp/data/media/0" "$tmp/cache/recovery"
# Fixed name so the ORS does not depend on the date nor contain command characters.
cp --reflink=auto -- "$zip_file" "$tmp/data/media/0/HyOS990.zip"
chmod 0755 "$tmp/data" "$tmp/data/media" "$tmp/data/media/0" "$tmp/cache" "$tmp/cache/recovery"
chmod 0644 "$tmp/data/media/0/HyOS990.zip"
cat > "$tmp/cache/recovery/openrecoveryscript" <<'ORS'
mount data
cmd chown 1000:1000 /data
cmd chmod 0771 /data
cmd chown 1023:1023 /data/media /data/media/0 /data/media/0/HyOS990.zip
cmd chmod 0770 /data/media /data/media/0
cmd chmod 0660 /data/media/0/HyOS990.zip
install /sdcard/HyOS990.zip
format data
reboot system
ORS
chmod 0644 "$tmp/cache/recovery/openrecoveryscript"
printf 'Creating unencrypted F2FS userdata and ext4 cache for TWRP...\n' >&2
truncate -s "$((size - 20480))" "$tmp/userdata.raw.img"
# No -g android: do not enable recent features or encryption implicitly.
mkfs.f2fs -f -t 0 -l userdata "$tmp/userdata.raw.img" > "$tmp/mkfs.log" 2>&1 || { cat "$tmp/mkfs.log" >&2; fail 'Failed to create F2FS userdata.'; }
sload.f2fs -f "$tmp/data" -t /data "$tmp/userdata.raw.img" > "$tmp/sload.log" 2>&1 || { cat "$tmp/sload.log" >&2; fail 'Failed to insert the ZIP into userdata.'; }
# 64 MiB, below the 600 MiB CACHE in the PIT collected from the S20+.
truncate -s 67108864 "$tmp/cache.raw.img"
mke2fs -q -t ext4 -b 4096 -I 256 -m 0 -L cache \
    -O none,has_journal,ext_attr,resize_inode,dir_index,filetype,extent,sparse_super,large_file,uninit_bg \
    -E lazy_itable_init=0,lazy_journal_init=0 -d "$tmp/cache" "$tmp/cache.raw.img"
img2simg "$tmp/userdata.raw.img" "$tmp/userdata.img"
img2simg "$tmp/cache.raw.img" "$tmp/cache.img"
mv -- "$tmp/userdata.img" "$dest/userdata.img"
mv -- "$tmp/cache.img" "$dest/cache.img"
printf 'USERDATA replaces existing data; boot into TWRP after flashing.\n' >&2
printf 'Temporary USERDATA: %s logical bytes; the ORS formats /data after installing the ZIP.\n' "$size" >&2
