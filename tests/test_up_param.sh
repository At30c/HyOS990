#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Tests modules/exynos990/up_param/hyos_up_param.c (host build) on synthetic up_param images: GNU and
# ustar tars of tiny JPEGs in an 8 MiB file, as the Samsung partition holds them. No Samsung file is
# needed (docs/splash-logo.md has the checks made on the real S20+ images).
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d); trap 'rm -rf -- "$work"' EXIT
fail() { echo "FAILED: $*" >&2; exit 1; }
cd "$work"
cc -std=c11 -D_GNU_SOURCE -O2 -Wall -Wextra -Werror -o tool "$ROOT/modules/exynos990/up_param/hyos_up_param.c"

# jpeg FILE MARKER W H [FILL [BYTES]]: SOI, a frame header (C0 baseline, C2 progressive), SOS, data, EOI.
jpeg() {
    local file=$1 marker=$2 w=$3 h=$4 fill=${5:-A} bytes=${6:-3000}
    {
        printf '\xff\xd8\xff\xe0\x00\x10JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00'
        printf "\\xff\\x$marker\\x00\\x11\\x08"
        printf "\\x$(printf %02x $((h >> 8)))\\x$(printf %02x $((h & 255)))"
        printf "\\x$(printf %02x $((w >> 8)))\\x$(printf %02x $((w & 255)))"
        printf '\x03\x01\x11\x00\x02\x11\x01\x03\x11\x01'
        printf '\xff\xda\x00\x0c\x03\x01\x00\x02\x11\x03\x11\x00\x3f\x00'
        head -c "$bytes" /dev/zero | tr '\0' "$fill"
        printf '\xff\xd9'
    } > "$file"
}
# image FORMAT OUT: up_param-like tar (owner dpi 1750, mode 0444, a fixed order) in an 8 MiB image.
image() {
    mkdir -p src; rm -f src/*
    jpeg src/logo.jpg c0 1440 3120 L; jpeg src/svb_orange.jpg c0 1248 2400 O; jpeg src/booting_warning.jpg c0 1248 584 W
    jpeg src/download.jpg c0 1440 1360 D; jpeg src/SUD_0.jpg c0 304 304 S
    (cd src && tar --format="$1" --owner=dpi:1750 --group=dpi:1750 --mode=0444 --mtime=@1739000000 \
        -cf ../"$2".tar SUD_0.jpg logo.jpg svb_orange.jpg download.jpg booting_warning.jpg)
    head -c $((8 << 20)) /dev/zero > "$2"
    dd if="$2".tar of="$2" conv=notrunc status=none
}
jpeg new.jpg c0 1440 3200 N
for format in gnu ustar; do
    image "$format" up
    ./tool list up | grep -q '# 5 members' || fail "$format: list"
    ./tool apply up --set logo.jpg=new.jpg --remove svb_orange.jpg --remove booting_warning.jpg --expect 1440x3200 \
        --backup bk > out.txt
    grep -q 'updated and read back' out.txt || fail "$format: apply"
    [[ $(tar tf up | tr '\n' ' ') == 'SUD_0.jpg logo.jpg download.jpg ' ]] || fail "$format: members or order: $(tar tf up | tr '\n' ' ')"
    mkdir -p x; rm -rf x/*; tar xf up -C x
    cmp -s x/logo.jpg new.jpg || fail "$format: logo not replaced"
    cmp -s x/download.jpg src/download.jpg && cmp -s x/SUD_0.jpg src/SUD_0.jpg || fail "$format: other members changed"
    # Headers of the kept members unchanged (owner, mode, time): the tar listing of them matches.
    diff <(tar tvf up.tar --full-time | grep -E 'SUD_0|download') <(tar tvf up --full-time | grep -E 'SUD_0|download') ||
        fail "$format: kept headers changed"
    [[ -f bk && $(stat -c %s bk) == $((8 << 20)) ]] || fail "$format: backup"
    ./tool apply up --set logo.jpg=new.jpg --remove svb_orange.jpg --remove booting_warning.jpg --backup bk2 | grep -q 'nothing written' ||
        fail "$format: second run wrote"
    [[ ! -e bk2 ]] || fail "$format: backup made without a write"
    rm -f bk
    echo "OK: $format tar: logo replaced, warnings removed, other members and headers kept, second run idempotent"
done

# Leftovers after the end of the archive (an older, longer archive) are zeroed.
image gnu up
printf 'LEFTOVER' | dd of=up bs=1 seek=$((6 << 20)) conv=notrunc status=none
./tool apply up --set logo.jpg=new.jpg > /dev/null
[[ $(dd if=up bs=1 skip=$((6 << 20)) count=8 status=none | tr -d '\0') == '' ]] || fail 'leftover not zeroed'
echo 'OK: data after the end of the archive zeroed'

# A pax archive (extended headers) is refused, not rewritten.
image posix up; cp up before
if ./tool apply up --set logo.jpg=new.jpg > /dev/null 2>&1; then fail 'pax archive accepted'; fi
cmp -s up before || fail 'pax archive written'
echo 'OK: pax archive refused'

# Refusals: nothing is written.
image gnu up; cp up before
jpeg prog.jpg c2 1440 3200; jpeg small.jpg c0 1440 3120; printf 'nope' > bad.jpg
for args in "--set logo.jpg=prog.jpg" "--set logo.jpg=small.jpg --expect 1440x3200" "--set logo.jpg=bad.jpg" \
            "--set missing.jpg=new.jpg" "--set logo.jpg=new.jpg --remove logo.jpg"; do
    # shellcheck disable=SC2086
    if ./tool apply up $args > /dev/null 2>err.txt; then fail "accepted: $args"; fi
    cmp -s up before || fail "written after a refusal: $args"
done
jpeg big.jpg c0 1440 3200 B $((9 << 20))
if ./tool apply up --set logo.jpg=big.jpg > /dev/null 2>&1; then fail 'oversized image accepted'; fi
printf 'X' | dd of=up bs=1 seek=0 conv=notrunc status=none
if ./tool list up > /dev/null 2>&1; then fail 'bad header checksum accepted'; fi
./tool check new.jpg --expect 1440x3200 > /dev/null || fail 'check of a good JPEG'
if ./tool check prog.jpg > /dev/null 2>&1; then fail 'check accepted a progressive JPEG'; fi
echo 'OK: progressive, wrong size, not a JPEG, unknown member, replace+remove, oversized and bad checksum refused'
echo 'All up_param tests passed.'
