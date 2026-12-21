#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Replaces values in the donor device_features (mist.xml) with the ones in features.txt, so HyperOS
# does not offer hardware the Galaxy M21s/F41 lacks (120 Hz, NFC, IR...). FeatureParser reads this file
# in Settings, SystemUI and the framework. Only existing entries are changed: a missing name fails the
# build, so a donor update cannot drop a change silently; "-name" removes an entry (absent is fine, so
# reapplying gives the same file).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
here=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
xml="$HYOS_PARTITION_DIR/etc/device_features/mist.xml"
[[ -f $xml ]] || fail "device_features missing: $xml"
mkdir -p -- "$HYOS_BUILD_DIR"
tmp="$HYOS_BUILD_DIR/mist.xml"
perl -e '
    use strict; use warnings;
    my ($list, $xml) = @ARGV;
    local $/; open my $f, "<", $xml or die "open $xml: $!\n"; my $s = <$f>; close $f;
    open my $l, "<", $list or die "open $list: $!\n"; my @lines = split /\n/, <$l>; close $l;
    for (@lines) {
        next if /^\s*(#|$)/;
        if (/^-([A-Za-z0-9_]+)\s*$/) {
            my $name = $1;
            my $n = ($s =~ s{^[ \t]*<(\w[\w-]*)\s+name="\Q$name\E"\s*>.*?</\1>[ \t]*\n}{}msg);
            $n <= 1 or die "$name: found $n times\n";
            next;
        }
        my ($name, $value) = /^([A-Za-z0-9_]+)=(.*)$/ or die "bad line: $_\n";
        if ($value =~ /^\[(.*)\]$/) {
            my @items = split /\s*,\s*/, $1;
            my $n = ($s =~ s{(<(\w+-array)\s+name="\Q$name\E"\s*>).*?(</\2>)}{
                my ($open, $close) = ($1, $3);
                $open . join("", map { "\n        <item>$_</item>" } @items) . "\n    " . $close
            }se);
            $n == 1 or die "array $name: found $n times\n";
        } else {
            my $n = ($s =~ s{(<(bool|integer|string|float)\s+name="\Q$name\E"\s*>)[^<]*(</\2>)}{$1$value$3}g);
            $n == 1 or die "$name: found $n times\n";
        }
    }
    print $s;
' "$here/features.txt" "$xml" > "$tmp" || fail 'could not apply features.txt'
cat -- "$tmp" > "$xml"
