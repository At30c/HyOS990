#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Generates DisplayDeviceConfig from the tables of the SM-G986B stock overlay.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

target="$HYOS_PARTITION_DIR/etc/displayconfig/display_id_0.xml"
# LineageOS vendor base: its HWC3 publishes the panel with an EDID-derived physical ID instead of
# 0 (SurfaceFlinger "allocate primary physical display id 4633128672291735937", 27/11/2026), so
# DisplayDeviceConfig never found display_id_0.xml and system_server died on the Samsung 0..486
# config.xml curve ("Min or max values are invalid", as on 17/11). The same curve is published
# under that ID too, on every successful exit.
lineage_id=4633128672291735937
publish_lineage() {
    local status=$?
    (( status == 0 )) && [[ -f $target ]] || return "$status"
    cp --preserve=mode,timestamps -- "$target" "${target%/*}/display_id_$lineage_id.xml"
}
trap publish_lineage EXIT
arrays=${HYOS_BRIGHTNESS_ARRAYS:-}
if [[ -z $arrays ]]; then
    # Samsung vendor overlay (framework-res__auto_generated_rro_vendor.apk), decoded and kept in
    # configs/samsung-stock/values since 29/11/2026.
    arrays="$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)/configs/samsung-stock/values/arrays.xml"
fi
[[ -f $arrays ]] || fail "brightness arrays missing: $arrays"

mkdir -p -- "${target%/*}" "$HYOS_BUILD_DIR"
temporary="$HYOS_BUILD_DIR/display_id_0.xml"
HYOS_BRIGHTNESS_XML="$arrays" perl -0 -e '
    use strict; use warnings;
    local $/; my $s = <>;
    sub values_of {
        my ($name) = @_;
        $s =~ m{<(?:array|integer-array) name="\Q$name\E">(.*?)</(?:array|integer-array)>}s
            or die "$name missing\n";
        my @v = $1 =~ m{<item>([^<]+)</item>}g;
        return @v;
    }
    my @b = values_of("config_screenBrightnessBacklight");
    my @n = values_of("config_screenBrightnessNits");
    @b == 272 && @n == 272 or die "tables must have 272 points\n";
    $b[0] == 0 && $b[-1] == 486 or die "expected Samsung range 0..486\n";
    $n[0] == 2 && $n[-1] == 800 or die "expected Samsung range 2..800 nits\n";
    for my $i (1 .. $#b) {
        $b[$i] > $b[$i - 1] or die "backlight not increasing at point $i\n";
        $n[$i] >= $n[$i - 1] or die "nits not increasing at point $i\n";
    }
    print qq{<?xml version="1.0" encoding="utf-8"?>\n};
    print qq{<!-- HyOS990: curve extracted from the SM-G986B stock overlay; backlight 0..486, driver 0..48600. -->\n};
    print qq{<displayConfiguration>\n    <screenBrightnessMap>\n};
    for my $i (0 .. $#b) {
        # The panel zero corresponds to the lowest lit level; Android reserves
        # zero for the screen off. The base smallest valid float is kept.
        my $value = $i == 0 ? "0.000366256" : sprintf("%.9f", $b[$i] / 486.0);
        $value =~ s/0+$//; $value =~ s/\.$/.0/;
        print qq{        <point><value>$value</value><nits>$n[$i]</nits></point>\n};
    }
    print qq{    </screenBrightnessMap>\n</displayConfiguration>\n};
' "$arrays" > "$temporary" || fail 'Failed to generate the Samsung brightness curve.'

[[ $(grep -c '<point>' "$temporary") -eq 272 ]] || fail 'Generated curve does not have 272 points.'
grep -q '<value>1\.0</value><nits>800</nits>' "$temporary" || \
    fail 'Generated curve does not end at 1.0/800 nits.'
if [[ -e $target ]]; then
    cmp -s -- "$temporary" "$target" && exit 0
    # The clean base may contain the old copy of the Xiaomi table created by an
    # earlier version of this same module. It is recognized strictly.
    if grep -q '<nits>3500\.0</nits>' "$target" && \
       grep -q '<transitionPoint>0\.374862654</transitionPoint>' "$target" && \
       grep -q '<height>2608</height>' "$target" && \
       grep -q '<width>1200</width>' "$target"; then
        cp --preserve=mode,timestamps -- "$temporary" "$target"
        exit 0
    fi
    fail 'existing diverging display_id_0.xml will not be overwritten.'
fi
cp --preserve=mode,timestamps -- "$temporary" "$target"
