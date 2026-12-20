#!/usr/bin/env bash
# HyOS990: extracts the vendor of the official LineageOS 24.0 nightly of a device (pinned in the catalog)
# as the LineageOS vendor base (docs/lineage-base.md, phase 2), in the same layout as the Samsung
# and HyperOS extractions, so scripts/port.sh and scripts/images.sh read it as the "lineage"
# source: fs/vendor, config/{fs_config,file_context}-vendor, config/avb/vendor.toml and
# partitions/filesystems.txt. The partition image is deleted afterwards (project rule).
# By At30c, GPL-3.0-or-later. The LineageOS build keeps its own licenses; the vendor blobs are
# Samsung's (G780FXXSNFYH1), redistributed by LineageOS.
#
# Usage: bash scripts/lineage_vendor.sh [DEVICE] [--input ZIP] [--reextract]
# Output: out/extract/lineage/<VENDOR_CODENAME>/<version>/ (devices/<device>/device.conf; the catalog
# entries named by VENDOR_CATALOG). y2s and y2slte share the y2s vendor (same SM-G986B base).
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
fail() { echo "Error: $*" >&2; exit 1; }
info() { echo "$*" >&2; }
input='' reextract=false device=y2s
while (( $# )); do
    case $1 in
        --input) input=${2:?}; shift 2 ;;
        --reextract) reextract=true; shift ;;
        [a-z0-9]*) device=$1; shift ;;
        -h|--help) sed -n '2,12p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_check_dependencies extract-lineage extract
hyos_load_device "$device" || exit 1
vendor_version=$(hyos_catalog VENDOR_VERSION) vendor_url=$(hyos_catalog VENDOR_URL) vendor_sha256=$(hyos_catalog VENDOR_SHA256) || exit 1

downloads="$HYOS_OUT_DIR/downloads/lineage/$HYOS_DEV_VENDOR_CODENAME"
base="$HYOS_OUT_DIR/extract/lineage/$HYOS_DEV_VENDOR_CODENAME"
dest="$base/$vendor_version"
mkdir -p -- "$downloads" "$base"
exec 9> "$base/.lineage-vendor.lock"
flock 9

# odm partition from vendor/odm: LineageOS builds odm inside the vendor, but HyperOS keeps its
# ODM identification props in a real odm partition (user decision, 26/11/2026). Same layout as
# an extracted odm: fs/odm, config/{fs_config,file_context}-odm; AVB template configs/avb/odm.toml (LineageOS has no odm.img;
# taken from the factory SM-G986B odm on 29/11/2026, since the Samsung firmware is no longer used).
lineage_odm() { # lineage_odm DIRECTORY
    local d=$1 model="$root/configs/avb/odm.toml"
    [[ ! -f $d/.stamps/odm.done ]] || return 0
    [[ -f $d/fs/vendor/odm/etc/build.prop ]] || fail 'vendor/odm/etc/build.prop missing in the LineageOS vendor.'
    [[ -f $model ]] || fail "odm AVB template missing: $model"
    rm -rf -- "$d/fs/odm"
    cp -a -- "$d/fs/vendor/odm" "$d/fs/odm"
    { printf ' 0 0 755 capabilities=0x0\n'
      awk '$1 ~ /^vendor\/odm\// { sub(/^vendor\//, "", $1); print }' "$d/config/fs_config-vendor"; } > "$d/config/fs_config-odm"
    { printf '/odm u:object_r:vendor_file:s0\n'
      awk '$1 ~ /^\/vendor\/odm\// { sub(/^\/vendor/, "", $1); print }' "$d/config/file_context-vendor"; } > "$d/config/file_context-odm"
    [[ $(wc -l < "$d/config/fs_config-odm") -gt 5 ]] || fail 'odm fs_config not generated.'
    cp -- "$model" "$d/config/avb/odm.toml"
    mkdir -p -- "$d/.stamps"; : > "$d/.stamps/odm.done"
}
# Official boot.img (ramdisk and header base of the LineageOS packages), dtbo.img and vbmeta.img.
lineage_stock() { # lineage_stock ZIP DIRECTORY
    local f
    mkdir -p -- "$2/stock"
    for f in boot.img dtbo.img vbmeta.img; do
        [[ ! -f $2/stock/$f ]] || continue
        unzip -p "$1" "$f" > "$2/stock/$f.part"
        mv -- "$2/stock/$f.part" "$2/stock/$f"
    done
}
if [[ -f $dest/.stamps/extract.done && $reextract == false ]]; then
    if [[ ! -f $dest/stock/boot.img ]]; then
        zip=${input:-"$downloads/$vendor_version.zip"}
        sha256sum --check --status <<< "$vendor_sha256  $zip" || fail "$zip does not match ${HYOS_DEV_VENDOR_CATALOG}_SHA256."
        lineage_stock "$zip" "$dest"
    fi
    lineage_odm "$dest"
    info "LineageOS vendor already extracted: $dest"
    exit 0
fi

# 1. Pinned ZIP (local copy first; the nightly URL expires).
zip=${input:-"$downloads/$vendor_version.zip"}
if [[ ! -f $zip ]]; then
    [[ -z $input ]] || fail "$input not found."
    info "Downloading $vendor_version.zip"
    curl --fail --location --proto '=https' --proto-redir '=https' --retry 3 \
        --output "$zip.part" "$vendor_url" || fail 'download failed (the nightly may have left the mirror).'
    mv -- "$zip.part" "$zip"
fi
sha256sum --check --status <<< "$vendor_sha256  $zip" || fail "$zip does not match ${HYOS_DEV_VENDOR_CATALOG}_SHA256."

# 2. vendor.new.dat.br + vendor.transfer.list -> vendor.img (same decoder as
#    scripts/bluetooth_sources.sh: transfer list v4, "new" commands only).
rm -rf -- "$dest"
temporary=$(mktemp -d "$base/.vendor.XXXXXX")
trap 'rm -rf -- "$temporary"' EXIT
mkdir -p -- "$temporary/partitions"
decode() { # decode PARTITION
    info "Decoding $1.new.dat.br"
    unzip -p "$zip" "$1.transfer.list" > "$temporary/$1.list"
    unzip -p "$zip" "$1.new.dat.br" | brotli -d -c | perl -e '
    use strict;
    use warnings;
    open my $list, "<", $ARGV[0] or die $!;
    my $version = <$list>;
    die "Unexpected transfer format\n" unless $version eq "4\n";
    scalar <$list> for 1..3;
    binmode STDIN;
    open my $image, ">:raw", $ARGV[1] or die $!;
    while (<$list>) {
        chomp;
        my ($command, $ranges) = split / /;
        next if $command eq "zero" || $command eq "erase";
        die "Unexpected transfer command: $command\n" unless $command eq "new";
        my ($count, @blocks) = split /,/, $ranges;
        die "Invalid block ranges\n" unless $count == @blocks && $count % 2 == 0;
        while (@blocks) {
            my ($start, $end) = splice @blocks, 0, 2;
            seek $image, $start * 4096, 0 or die $!;
            for ($start .. $end - 1) {
                read(STDIN, my $block, 4096) == 4096 or die "Incomplete block\n";
                print {$image} $block or die $!;
            }
        }
    }
    read(STDIN, my $extra, 1) == 0 or die "Trailing data\n";
    close $image or die $!;
' "$temporary/$1.list" "$temporary/partitions/$1.img"
    rm -f -- "$temporary/$1.list"
}
decode vendor
img="$temporary/partitions/vendor.img"
[[ $(tail -c 64 -- "$img" | head -c 4) == AVBf ]] || fail 'vendor.img has no AVB footer.'
printf 'vendor.img\terofs\t%s\n' "$(stat -c %s -- "$img")" > "$temporary/partitions/filesystems.txt"
# Builds with a real odm partition (Exynos 9611): taken as it is instead of vendor/odm.
odm_img=''
if unzip -Z1 "$zip" | grep -x odm.transfer.list > /dev/null; then
    decode odm; odm_img="$temporary/partitions/odm.img"
    printf 'odm.img\terofs\t%s\n' "$(stat -c %s -- "$odm_img")" >> "$temporary/partitions/filesystems.txt"
fi

# 3. AVB template, contents and fs_config/file_context (scripts/unpack_partitions.sh).
mkdir -p -- "$temporary/config/avb"
avbroot avb unpack -q -i "$img" --output-info "$temporary/config/avb/vendor.toml" --no-output-raw \
    --log-level warn || fail 'unreadable AVB metadata in vendor.img.'
if [[ -n $odm_img ]]; then
    avbroot avb unpack -q -i "$odm_img" --output-info "$temporary/config/avb/odm.toml" --no-output-raw \
        --log-level warn || cp -- "$root/configs/avb/odm.toml" "$temporary/config/avb/odm.toml"
fi
bash "$root/scripts/unpack_partitions.sh" "$temporary"
[[ -f $temporary/fs/vendor/build.prop && -s $temporary/config/fs_config-vendor && -s $temporary/config/file_context-vendor ]] || \
    fail 'unpacking the LineageOS vendor did not produce fs/vendor and its config.'
lineage_stock "$zip" "$temporary"
if [[ -n $odm_img ]]; then mkdir -p -- "$temporary/.stamps"; : > "$temporary/.stamps/odm.done"; else lineage_odm "$temporary"; fi
rm -f -- "$img" ${odm_img:+"$odm_img"}
cat > "$temporary/ORIGIN.txt" <<EOF
LineageOS vendor base for HyOS990 (scripts/lineage_vendor.sh)
Package: $vendor_version.zip
SHA-256: $vendor_sha256
URL: $vendor_url
Fingerprint: $(sed -n 's/^ro.vendor.build.fingerprint=//p' "$temporary/fs/vendor/build.prop")
EOF
mkdir -p -- "$temporary/.stamps"
: > "$temporary/.stamps/extract.done"
trap - EXIT
mv -- "$temporary" "$dest"
info "LineageOS vendor extracted to $dest"
