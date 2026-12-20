#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates the DisplayDeviceConfig of the F41 panel from curve.txt. The Samsung HWC3 publishes the
# panel as 4633128631561747585 (read on LineageOS, 20/12/2026; the S20+ one is
# 4633128672291735937, although both libraries carry the same EDID); display_id_0.xml covers a composer that publishes 0. Without a matching
# file system_server takes the integer arrays of the vendor overlay and dies, as on the S20+
# (docs/boot-loop-20261117-brightness.md).
# The LineageOS light HAL multiplies the 0..255 level by max_brightness (365), so the float
# brightness is backlight / 365.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
dir="$HYOS_PARTITION_DIR/etc/displayconfig"
mkdir -p -- "$dir" "$HYOS_BUILD_DIR"
xml="$HYOS_BUILD_DIR/display.xml"
perl -ne '
    BEGIN { print qq{<?xml version="1.0" encoding="utf-8"?>\n<!-- HyOS990: LineageOS f41 curve, backlight 0..365. -->\n},
                  qq{<displayConfiguration>\n    <screenBrightnessMap>\n}; our ($pb, $pn, $n) = (-1, 0, 0); }
    next if /^\s*(#|$)/;
    /^(\d+) (\d+)$/ or die "invalid line $.\n";
    my ($b, $nits) = ($1, $2);
    $b > $pb && $nits >= $pn or die "curve not increasing at line $.\n";
    ($pb, $pn) = ($b, $nits); $n++;
    # Zero is the screen off in Android; the lowest lit level keeps the smallest valid float.
    my $v = $b == 0 ? "0.000366256" : sprintf("%.9f", $b / 365);
    $v =~ s/0+$//; $v =~ s/\.$/.0/;
    print qq{        <point><value>$v</value><nits>$nits</nits></point>\n};
    END { $pb == 365 && $n > 100 or die "incomplete curve\n";
          print qq{    </screenBrightnessMap>\n</displayConfiguration>\n}; }
' "$HYOS_MODULE_DIR/curve.txt" > "$xml" || fail 'brightness curve not generated.'
for id in 0 4633128631561747585; do
    [[ ! -e $dir/display_id_$id.xml ]] || fail "display_id_$id.xml already exists."
    install -m 0644 -- "$xml" "$dir/display_id_$id.xml"
done
printf -- '- Panel brightness: %s points\n' "$(grep -c '<point>' "$xml")" >&2
