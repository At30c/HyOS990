#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Extractor tests with small synthetic packages (no network and no real firmware).
# They also need lpmake (AOSP) to build the test super images.
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
SCRIPT="$ROOT/scripts/extractor.sh"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
# lpmake comes from the android-tools build of the catalog (out/tools/android-tools/bin).
export PATH="${HYOS_TOOLS_DIR:-$ROOT/out/tools}/android-tools/bin:$PATH"
for tool in lpmake; do command -v "$tool" >/dev/null || { echo "Test tool missing: $tool" >&2; exit 1; }; done
export HYOS_OUT_DIR="$work/outroot"
# Local tools (avbroot) still come from the project out/tools.
export HYOS_TOOLS_DIR="${HYOS_TOOLS_DIR:-$ROOT/out/tools}"
expect_fail() {
    if "$@" > "$work/failure.log" 2>&1; then
        echo "FAILED: command should have failed: $*" >&2
        exit 1
    fi
}

# Partitions with ext4 (0xEF53 at 1080) and EROFS (0xE0F5E1E2 at 1024) signatures.
mkdir -p "$work/src"
head -c 3145728 /dev/urandom > "$work/src/system.img"
printf '\x53\xef' | dd of="$work/src/system.img" bs=1 seek=1080 conv=notrunc status=none
head -c 1048576 /dev/urandom > "$work/src/vendor.img"
printf '\xe2\xe1\xf5\xe0' | dd of="$work/src/vendor.img" bs=1 seek=1024 conv=notrunc status=none
make_super() {
    lpmake --metadata-size 65536 --super-name super --metadata-slots 2 --device super:16777216 \
        --group main:8388608 --partition system:readonly:3145728:main --image system="$work/src/system.img" \
        --partition vendor:readonly:1048576:main --image vendor="$work/src/vendor.img" "$@" >/dev/null 2>&1
}

# HyperOS: Fastboot tgz with raw super; requires the downloader manifest.
pkg=nezha_images_OS9.0.1.0.TESTCNXM_17.0
mkdir -p "$work/$pkg/images"
make_super --output "$work/$pkg/images/super.img"
printf boot > "$work/$pkg/images/boot.img"
printf data > "$work/$pkg/images/userdata.img"
printf '#!/bin/sh\n' > "$work/$pkg/flash_all.sh"
hdir="$HYOS_OUT_DIR/downloads/hyperos/nezha"
mkdir -p "$hdir"
tgz="$hdir/nezha_images_OS9.0.1.0.TESTCNXM_20260101.0000.00_17.0_cn_0123456789.tgz"
tar -czf "$tgz" -C "$work" "$pkg"
expect_fail "$SCRIPT" hyperos
grep -q 'No hyperos package downloaded' "$work/failure.log"
expect_fail "$SCRIPT" hyperos --input "$tgz"
grep -q 'Downloader manifest missing' "$work/failure.log"
printf '{"verified_md5": "x"}\n' > "$tgz.json"
"$SCRIPT" hyperos --skip-filesystems > "$work/hyperos.out" 2> "$work/hyperos.err"
hdest="$HYOS_OUT_DIR/extract/hyperos/nezha/OS9.0.1.0.TESTCNXM"
[[ $(cat "$work/hyperos.out") == "$hdest" ]]
cmp "$hdest/partitions/system.img" "$work/src/system.img"
[[ -f $hdest/package/images/boot.img && -f $hdest/package/flash_all.sh && ! -e $hdest/package/images/userdata.img ]]
[[ ! -e $hdest/package/images/super.img ]]
grep -q 'Unpacking tgz: 100%' "$work/hyperos.err"
! grep -q 'Converting sparse super' "$work/hyperos.err"
echo 'OK: HyperOS unpacked with raw super and manifest required'
# A new run skips the completed steps.
"$SCRIPT" hyperos extract --skip-filesystems > /dev/null 2> "$work/again.err"
grep -q 'already available; reusing' "$work/again.err"
! grep -q '100%' "$work/again.err"
echo 'OK: rerun reuses completed steps'
[[ -s $hdest/.stamps/extract.done && -s $hdest/.stamps/extract.files ]]
rm -- "$hdest/partitions/vendor.img"
"$SCRIPT" hyperos extract --skip-filesystems > /dev/null 2> "$work/missing.err"
grep -q 'missing; redoing' "$work/missing.err"
cmp "$hdest/partitions/vendor.img" "$work/src/vendor.img"
echo 'OK: missing extracted file invalidates the stamp and redoes the extraction'
# --keep-intermediate with --force redoes and keeps the intermediate files.
"$SCRIPT" hyperos --skip-filesystems --force --keep-intermediate > /dev/null 2>&1
[[ -f $hdest/package/images/super.img ]]
cmp "$hdest/partitions/system.img" "$work/src/system.img"
echo 'OK: --force and --keep-intermediate'

# Regional codename with underscore (global ROM).
gdir="$HYOS_OUT_DIR/downloads/hyperos/nezha_global"
mkdir -p "$gdir"
gtgz="$gdir/nezha_global_images_OS9.0.1.0.TESTMIXM_20260101.0000.00_17.0_global_0123456789.tgz"
cp "$tgz" "$gtgz"; cp "$tgz.json" "$gtgz.json"
"$SCRIPT" hyperos --input "$gtgz" --skip-filesystems > "$work/global.out" 2> "$work/global.err"
[[ $(cat "$work/global.out") == "$HYOS_OUT_DIR/extract/hyperos/nezha_global/OS9.0.1.0.TESTMIXM" ]]
rm -rf "$gdir"
echo 'OK: regional codename (nezha_global) recognized'

# Two candidate packages require --input; invalid options refused.
cp "$tgz" "${tgz/OS9/OS8}"; cp "$tgz.json" "${tgz/OS9/OS8}.json"
expect_fail "$SCRIPT" hyperos
grep -q 'More than one' "$work/failure.log"
expect_fail "$SCRIPT" xiaomi
expect_fail "$SCRIPT" samsung
grep -q 'use hyperos' "$work/failure.log"
expect_fail "$SCRIPT" hyperos --output
expect_fail "$SCRIPT" hyperos --unknown
expect_fail "$SCRIPT" hyperos --input "$work/nonexistent.tgz"
HYOS_DEPS_FORCE=1 "$SCRIPT" hyperos check-deps 2> "$work/deps.err"
# Message from dependencies.sh: only the group name is checked.
grep -q 'extract-hyperos' "$work/deps.err"
"$SCRIPT" --help | grep -q 'partitions/'
echo 'OK: option validation and dependency check'
echo 'All extractor tests passed.'
