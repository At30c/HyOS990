#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Small real images, without root, mounting, firmware or device.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
mkdir -p "${HYOS_OUT_DIR:-$ROOT/out}/tmp"
work=$(mktemp -d "${HYOS_OUT_DIR:-$ROOT/out}/tmp/test-recovery-images.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
work=$(readlink -f -- "$work")
printf 'test installer content\n' > "$work/content"
(cd "$work" && zip -q input.zip content)
bash "$ROOT/scripts/recovery_images.sh" "$work/input.zip" auto "$work/images" > "$work/creation.log" 2>&1 || { cat "$work/creation.log"; exit 1; }
for part in userdata cache; do
    [[ $(od -An -tx1 -N4 "$work/images/$part.img" | tr -d ' \n') == 3aff26ed ]]
    simg2img "$work/images/$part.img" "$work/$part.raw.img"
done
fsck.f2fs -t "$work/userdata.raw.img" > "$work/tree.log"
grep -q 'media <ino' "$work/tree.log"
grep -q '0 <ino' "$work/tree.log"
inode=$(sed -n 's/.*HyOS990.zip <ino = 0x\([0-9a-f]*\)>.*/\1/p' "$work/tree.log")
[[ -n $inode ]]
(cd "$work" && printf 'Y\n' | dump.f2fs -i "$inode" userdata.raw.img > dump.log)
[[ $(sha256sum < "$work/lost_found/HyOS990.zip") == $(sha256sum < "$work/input.zip") ]]
grep -q 'superblock features = 0' "$work/dump.log"
e2fsck -fn "$work/cache.raw.img" > "$work/cache.log" 2>&1
debugfs -R 'cat /recovery/openrecoveryscript' "$work/cache.raw.img" > "$work/ors" 2>/dev/null
grep -qx 'install /sdcard/HyOS990.zip' "$work/ors"
[[ $(tail -n 3 "$work/ors") == $'install /sdcard/HyOS990.zip\nformat data\nreboot system' ]]
[[ $(grep -c '^format data$' "$work/ors") == 1 ]]
if grep -Eq '^wipe ' "$work/ors"; then exit 1; fi
[[ $(stat -c %s "$work/images/userdata.img") -lt $(stat -c %s "$work/userdata.raw.img") ]]
if bash "$ROOT/scripts/recovery_images.sh" "$work/input.zip" auto "$work/images" > "$work/repeated.log" 2>&1; then exit 1; fi
if bash "$ROOT/scripts/recovery_images.sh" "$work/input.zip" 4096 "$work/invalid" > "$work/invalid.log" 2>&1; then exit 1; fi
echo 'OK: real sparse, intact ZIP in F2FS userdata, ext4 cache and ORS installs before formatting /data and rebooting.'
