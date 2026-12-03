#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Fetches the pinned LineageOS 19.1 vendor and extracts the ARM32 Bluetooth files listed in
# the module manifest, checking every file by SHA-256.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
manifest="$root/platforms/exynos990/port/vendor/LineageOS/bluetooth/bluetooth.sha256"
base="$HYOS_TOOLS_DIR/audio-lineage/lineage-19.1-20220323"
dest="$base/bluetooth-arm32"
verify() { (cd -- "$1" && sha256sum --check --strict --status "$manifest"); }

case ${1:-prepare} in
    check)
        if ! verify "$dest" 2>/dev/null; then
            printf 'Error: LineageOS Bluetooth missing or diverging. Run bash scripts/bluetooth_sources.sh prepare.\n' >&2
            exit 1
        fi
        exit 0 ;;
    prepare) ;;
    *) printf 'Usage: bash scripts/bluetooth_sources.sh [prepare|check]\n' >&2; exit 2 ;;
esac
for tool in curl sha256sum unzip brotli perl debugfs flock; do
    command -v "$tool" >/dev/null || {
        printf 'Error: Bluetooth dependency missing: %s\n' "$tool" >&2
        exit 1
    }
done
# "referencia" (reference) keeps its name: it holds the already downloaded ROM.
mkdir -p -- "$base/referencia"
exec 9>"$base/.bluetooth.lock"
flock 9
verify "$dest" 2>/dev/null && exit 0
temporary=$(mktemp -d "$base/.bluetooth.XXXXXX")
trap 'rm -rf -- "$temporary"' EXIT
rom="$base/referencia/$HYOS_LINEAGE_AUDIO_VERSION.zip"
if ! sha256sum --check --status <<< "$HYOS_LINEAGE_AUDIO_SHA256  $rom"; then
    curl --fail --location --proto '=https' --proto-redir '=https' --retry 3 \
        --output "$temporary/rom.zip" "$HYOS_LINEAGE_AUDIO_URL"
    sha256sum --check --status <<< "$HYOS_LINEAGE_AUDIO_SHA256  $temporary/rom.zip"
    mv -- "$temporary/rom.zip" "$rom"
fi
unzip -p "$rom" vendor.transfer.list > "$temporary/vendor.list"
unzip -p "$rom" vendor.new.dat.br | brotli -d -c | perl -e '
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
' "$temporary/vendor.list" "$temporary/vendor.img"
mkdir -p "$temporary/files/lib/hw"
while read -r hash path; do
    # The pinned list limits both the extracted files and the destinations.
    debugfs -R "dump /$path \"$temporary/files/$path\"" "$temporary/vendor.img"
done < "$manifest"
verify "$temporary/files"
mkdir -p "$dest/lib/hw"
while read -r hash path; do
    mv -f -- "$temporary/files/$path" "$dest/$path"
done < "$manifest"
printf 'LineageOS Bluetooth checked in %s\n' "$dest"
