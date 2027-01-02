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
# Without the downloaded package, the complete extraction of the configured donor is reused (02/01/2027):
# not for a level 3 request when only level 2 was done, not with --force, and two matches need --version.
printf 'DEVICE=nezha\nREGION=CNXM\nMETHOD=Fastboot\nVERSION=latest\n' > "$work/nezha.conf"
[[ $(cat "$hdest/.stamps/source") == "${tgz##*/}" ]]
mkdir "$work/aside"; mv -- "$tgz" "$tgz.json" "$work/aside/"
"$SCRIPT" hyperos --config "$work/nezha.conf" --skip-filesystems > "$work/nopkg.out" 2> "$work/nopkg.err"
[[ $(cat "$work/nopkg.out") == "$hdest" ]]
grep -q 'no longer downloaded; reusing the complete extraction' "$work/nopkg.err"
expect_fail "$SCRIPT" hyperos --config "$work/nezha.conf"
grep -q 'No hyperos package of nezha' "$work/failure.log"
expect_fail "$SCRIPT" hyperos --config "$work/nezha.conf" --skip-filesystems --force
grep -q 'No hyperos package of nezha' "$work/failure.log"
[[ -s $hdest/.stamps/extract.done ]]
cp -a -- "$hdest" "${hdest/OS9/OS8}"
expect_fail "$SCRIPT" hyperos --config "$work/nezha.conf" --skip-filesystems
grep -q 'more than one complete extraction matches; choose with --version: OS8.0.1.0.TESTCNXM OS9.0.1.0.TESTCNXM' "$work/failure.log"
"$SCRIPT" hyperos --config "$work/nezha.conf" --version OS9.0.1.0.TESTCNXM --skip-filesystems > "$work/nopkg.out" 2> /dev/null
[[ $(cat "$work/nopkg.out") == "$hdest" ]]
rm -rf -- "${hdest/OS9/OS8}"
mv -- "$work/aside/"* "$hdir/"
echo 'OK: without the package the complete extraction is reused (level, --force and --version kept)'

# Regional codename with underscore (global ROM).
gdir="$HYOS_OUT_DIR/downloads/hyperos/nezha_global"
mkdir -p "$gdir"
gtgz="$gdir/nezha_global_images_OS9.0.1.0.TESTMIXM_20260101.0000.00_17.0_global_0123456789.tgz"
cp "$tgz" "$gtgz"; cp "$tgz.json" "$gtgz.json"
"$SCRIPT" hyperos --input "$gtgz" --skip-filesystems > "$work/global.out" 2> "$work/global.err"
[[ $(cat "$work/global.out") == "$HYOS_OUT_DIR/extract/hyperos/nezha_global/OS9.0.1.0.TESTMIXM" ]]
rm -rf "$gdir"
echo 'OK: regional codename (nezha_global) recognized'


# Recovery package (full A/B OTA): payload.bin stored in the ZIP, one image per partition.
mkdir -p "$work/ota"
cat > "$work/payload.pl" <<'PERL'
use strict; my ($dir, $out, $bad) = @ARGV; my ($data, $man) = ('', '');
sub v { my $n = shift; my $s = ''; while ($n > 127) { $s .= chr($n & 127 | 128); $n >>= 7 } $s . chr $n }
sub num { v($_[0] << 3) . v($_[1]) } sub str { v($_[0] << 3 | 2) . v(length $_[1]) . $_[1] }
sub file { local $/; open my $h, '<:raw', $_[0] or die; <$h> }
my %how = (system => [8, 'xz -c'], vendor => [1, 'bzip2 -c'], init_boot => [0, 'cat']);
$man .= num(3, 4096);
for my $p (qw(init_boot system vendor)) {
    my $img = "$dir/$p.img"; my $size = -s $img; my ($sum) = split ' ', `sha256sum $img`; $sum = 'ab' x 32 if $bad;
    my ($t, $c) = @{$how{$p}}; my $z = `$c < $img`;
    my $op = num(1, $t) . num(2, length $data) . num(3, length $z) . str(6, num(2, $size / 4096)); $data .= $z;
    $man .= str(13, str(1, $p) . str(7, num(1, $size) . str(2, pack 'H*', $sum)) . str(8, $op));
}
$man .= str(15, str(1, str(1, 'main') . str(3, 'system') . str(3, 'vendor')));
open my $o, '>:raw', $out or die; print $o pack('a4Q>Q>N', 'CrAU', 2, length $man, 0), $man, $data; close $o or die;
PERL
cp "$work/src/system.img" "$work/src/vendor.img" "$work/ota/"; head -c 8192 /dev/urandom > "$work/ota/init_boot.img"
perl "$work/payload.pl" "$work/ota" "$work/payload.bin"
rdir="$HYOS_OUT_DIR/downloads/hyperos/mist"; mkdir -p "$rdir"
rzip="$rdir/mist-ota_full-OS9.0.1.0.TESTCNXM-user-17.0-0123456789.zip"
(cd "$work" && zip -q -0 "$rzip" payload.bin); printf '{"verified_md5": "x"}\n' > "$rzip.json"
printf 'DEVICE=mist\nREGION=CNXM\nMETHOD=Recovery\nVERSION=latest\n' > "$work/mist.conf"
"$SCRIPT" hyperos --config "$work/mist.conf" --skip-filesystems > "$work/rec.out" 2> "$work/rec.err" || { cat "$work/rec.err" >&2; exit 1; }
rdest="$HYOS_OUT_DIR/extract/hyperos/mist/OS9.0.1.0.TESTCNXM"
[[ $(cat "$work/rec.out") == "$rdest" ]]
cmp "$rdest/partitions/system.img" "$work/src/system.img"; cmp "$rdest/partitions/vendor.img" "$work/src/vendor.img"
cmp "$rdest/stock/init_boot.img" "$work/ota/init_boot.img"; [[ ! -e $rdest/partitions/init_boot.img ]]
# The Fastboot package of another method is not taken, and a partition that differs from the manifest is refused.
sed 's/Recovery/Fastboot/' "$work/mist.conf" > "$work/mist-fb.conf"
expect_fail "$SCRIPT" hyperos --config "$work/mist-fb.conf"; grep -q 'No hyperos package of mist' "$work/failure.log"
perl "$work/payload.pl" "$work/ota" "$work/payload.bin" bad; rm "$rzip"; (cd "$work" && zip -q -0 "$rzip" payload.bin)
expect_fail "$SCRIPT" hyperos --config "$work/mist.conf" --skip-filesystems --force
grep -q 'differs from the manifest' "$work/failure.log"
rm -rf "$rdir"
echo 'OK: Recovery package (payload.bin) split and checked against its manifest'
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
