# SPDX-License-Identifier: GPL-3.0-or-later
# Galaxy F41 / M21s values for the HyperOS (mist or rodin) Product overlays. Density: ro.sf.lcd_density 440
# (product/Panel density, PANEL_DENSITY in devices/f41/device.conf), 2.75 px per dp.
use strict;
use warnings;

my ($apk, $folder) = @ARGV;
# The LineageOS f41 cutout path is in dp at its 420 dpi; in pixels it keeps the physical size at our 440 dpi.
sub cutout_px { my $s = read_file("$ENV{HYOS_F41_VALUES}/strings.xml");
    $s =~ m{<string name="config_mainBuiltInDisplayCutout">([^<]+)</string>} or die "F41 cutout missing\n";
    my $p = $1; $p =~ s/\s*\@dp\s*$// or die "F41 cutout is not in dp\n";
    $p =~ s/(-?\d*\.?\d+)/sprintf("%.2f", $1 * 2.625) + 0/ge; return $p; }
sub read_file { my ($f) = @_; open my $i, '<', $f or die "$f: $!"; local $/; return <$i>; }
sub write_file { my ($f, $x) = @_; open my $o, '>', $f or die "$f: $!"; print {$o} $x; close $o or die "$f: $!"; }
sub replace {
    my ($file, $name, $source) = @_;
    my $xml = read_file($file);
    my $count = ($xml =~ s{(<([\w-]+)\b[^>]*\bname="\Q$name\E"[^>]*>).*?(</\2>)}{$1$source$3}gs);
    $count += ($xml =~ s{<([\w-]+)\b([^>]*\bname="\Q$name\E"[^>]*?)\s*/>}{<$1$2>$source</$1>}gs) unless $count;
    $count == 1 or die "$file: expected one $name resource\n";
    write_file($file, $xml);
}
# set_dimen: the dimension in every values* folder of the overlay that has it (rodin keeps the status bar paddings in
# values-port, which would hide a values/ copy in portrait); added to values/dimens.xml when no folder has it (rodin
# has no corner mask heights: the overlay then overrides the SystemUI resource by name). 27/12/2026.
sub set_dimen {
    my ($folder, $name, $value) = @_;
    my $res = "$folder/..";
    opendir my $d, $res or die "$res: $!";
    my @files = map { "$res/$_/dimens.xml" } grep { /^values/ && -f "$res/$_/dimens.xml" } sort readdir $d;
    closedir $d;
    my $n = 0;
    for my $file (@files) {
        next unless read_file($file) =~ /\bname="\Q$name\E"/;
        replace($file, $name, $value);
        $n++;
    }
    return if $n;
    my $file = "$folder/dimens.xml";
    my $xml = -f $file ? read_file($file) : qq{<?xml version="1.0" encoding="utf-8"?>\n<resources>\n</resources>\n};
    $xml =~ s{</resources>}{    <dimen name="$name">$value</dimen>\n</resources>} or die "$file: no </resources>\n";
    write_file($file, $xml);
}
sub items { my ($name) = @_; my $x = read_file("$ENV{HYOS_F41_VALUES}/arrays.xml");
    $x =~ m{<integer-array name="\Q$name\E">(.*?)</integer-array>}s or die "F41 value missing: $name\n"; return $1 =~ /<item>([^<]+)<\/item>/g; }
sub xml_items { return join '', map { "\n        <item>$_</item>" } @_; }

if ($apk eq "cutout-px") { print cutout_px(); exit 0; }
if ($apk eq 'AospFrameworkResOverlay') {
    # Panel curve: driver level 0..365 -> nits (LineageOS f41). The LineageOS light HAL turns the
    # 0..255 level into level * 365 / 255.
    my @curve;
    open my $c, '<', $ENV{HYOS_F41_CURVE} or die "curve: $!";
    while (<$c>) { next if /^\s*(#|$)/; my ($b, $n) = split; push @curve, [$b, $n]; }
    my $nits = sub {
        my ($level) = @_; my $d = $level * 365 / 255;
        for my $i (1 .. $#curve) {
            my ($b0, $n0) = @{$curve[$i - 1]}; my ($b1, $n1) = @{$curve[$i]};
            next if $d > $b1;
            return sprintf('%.1f', $n0 + ($n1 - $n0) * ($d - $b0) / ($b1 - $b0));
        }
        return $curve[-1][1];
    };
    my @levels = items('config_autoBrightnessLevels');
    my @lcd = items('config_autoBrightnessLcdBacklightValues');
    @lcd == @levels + 1 or die "F41 auto-brightness arrays do not match\n";
    my $arrays = "$folder/arrays.xml";
    replace($arrays, 'config_autoBrightnessLevels', xml_items(@levels) . "\n    ");
    replace($arrays, 'config_autoBrightnessDisplayValuesNits', xml_items(map { $nits->($_) } @lcd) . "\n    ");
    # The nits curve above replaces the 0..255 one; empty so the common overlay does not bring the mist array back.
    replace($arrays, 'config_autoBrightnessLcdBacklightValues', '');
    # LineageOS default 128 and dim 13 of 255, as floats of the 0..365 curve.
    replace("$folder/dimens.xml", 'config_screenBrightnessSettingDefaultFloat', sprintf('%.6f', 128 * 365 / 255 / 365));
    replace("$folder/dimens.xml", 'config_screenBrightnessDimFloat', sprintf('%.6f', 13 * 365 / 255 / 365));
    # MIUI_BRIGHTNESS_ON of BrightnessSynchronizer (mist: 4095, a 12-bit panel). brightnessFloatToInt maps the
    # brightness to 1..this value and the LineageOS light HAL takes 0..255: 8-bit like AOSP.
    replace("$folder/integers.xml", "config_screenBrightnessSettingMaximum_hyper", "255");
    # With FACE_UNLOCK=samsung (vendor/Samsung face unlock, 27/12/2026) the Samsung face HAL, HIDL, which the framework
    # drives only from this list: sensor 1, face (8), weak (255), as on the S20+. The fingerprint is the AIDL HAL,
    # found by itself (sensor 0); port/system/Samsung face unlock in the framework keeps it out of the HIDL path.
    # FACE_UNLOCK=hyos (27/12/2026): the HyOS990 face HAL is AIDL, found by itself too (sensor 1): no entry.
    if (($ENV{HYOS_DEV_FACE_UNLOCK} // "") eq "samsung") {
        my $xml = read_file($arrays);
        $xml =~ /name="config_biometric_sensors"/ and die "config_biometric_sensors already exists in the overlay\n";
        $xml =~ s{</resources>}{    <string-array name="config_biometric_sensors">\n        <item>1:8:255</item>\n    </string-array>\n</resources>}
            or die "$arrays: closing </resources> missing\n";
        write_file($arrays, $xml);
    }
} elsif ($apk eq 'DevicesAndroidOverlay') {
    # Private framework interpolator, as on the S20+ (aapt2 refuses it otherwise).
    my $animation = "$folder/../anim/wallpaper_open_exit.xml";
    if (-f $animation) { my $a = read_file($animation); $a =~ s/\@android:interpolator\/decelerate_quart/\@*android:interpolator\/decelerate_quart/g; write_file($animation, $a); }
    # Radius of the app window in gestures and open/close animations: 110 px, chosen on the device (mist: 144 px).
    # The screen corner masks are images with the panel radii (60/48 px, masks.pl), not these values.
    my %d = (rounded_corner_radius => '40.0dp', rounded_corner_radius_top => '40.0dp', rounded_corner_radius_bottom => '40.0dp',
        # Status bar: the S20+ proportion (85 px on a 1080 px wide panel, 31 dp), taller than the 29.4 dp waterdrop.
        status_bar_height_default => '31.0dp', status_bar_height_portrait => '31.0dp');
    # Every values* folder that has them: amethyst (27/12/2026) also declares them in values-anydpi, which wins over
    # values/, so the status bar stayed at the donor 130 px and the window corners at its radius.
    set_dimen($folder, $_, $d{$_}) for sort keys %d;
    replace("$folder/strings.xml", "config_mainBuiltInDisplayCutout", cutout_px());
    # Display shape of the 1080x2340 panel (the mist one is 1080x2400), same 20 px corners.
    replace("$folder/strings.xml", "config_mainDisplayShape", "M20 0h1040s20 0 20 20v2300s0 20 -20 20h-1040s-20 0 -20 -20v-2300s0 -20 20 -20");
} elsif ($apk eq 'DevicesOverlay') {
    # mist paddings (13 and 17 px in its 118 px bar) kept in proportion for the 85 px bar.
    set_dimen($folder, 'status_bar_padding_top', '3.42dp');
    set_dimen($folder, 'status_bar_padding_bottom', '4.45dp');
    set_dimen($folder, 'rounded_corner_content_padding', '20.0dp');
    # Middle of the 29.4 dp waterdrop.
    set_dimen($folder, 'cut_out_center_y', '14.7dp');
    # Heights of the corner masks made by masks.pl (compile.sh).
    set_dimen($folder, "new_round_height_top", "96.0px");
    set_dimen($folder, "new_round_height_bottom", "56.0px");
} elsif ($apk eq "MiuiFrameworkResOverlay") {
    # mist declares an 11-bit panel (config_backlightBit 11): LightsManagerImpl.brightnessToColor then sends
    # the 0..2047 level instead of the 8-bit color, and the LineageOS light HAL reads only the low byte, so the
    # panel level ran in a saw tooth (1..40, back to 1) along the slider (measured 20/12/2026). 8 bits = AOSP path.
    replace("$folder/integers.xml", "config_backlightBit", "8");
} else {
    die "Unknown overlay: $apk\n";
}
