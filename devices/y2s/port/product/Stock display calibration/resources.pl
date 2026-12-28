# SPDX-License-Identifier: GPL-3.0-or-later
use strict;
use warnings;

my ($apk, $folder) = @ARGV;
sub read_file {
    my ($file) = @_;
    open my $input, '<', $file or die "$file: $!";
    local $/;
    return <$input>;
}

sub replace {
    my ($file, $name, $source) = @_;
    my $xml = read_file($file);
    my $count = ($xml =~ s{(<([\w-]+)\b[^>]*\bname="\Q$name\E"[^>]*>).*?(</\2>)}{$1$source$3}gs);
    $count == 1 or die "$file: expected one $name resource\n";
    open my $output, '>', $file or die "$file: $!";
    print {$output} $xml;
    close $output or die "$file: $!";
}

# The Xiaomi overlays carry the status bar in fixed px. With the resolution
# switch (WQHD+ 480 dpi -> FHD+ 360 dpi) the bar shrinks, but the px paddings
# do not, cutting off the clock. They are converted to dp at the panel default density
# (ro.sf.lcd_density=480): WQHD+ stays identical and FHD+ scales along.
sub px_to_dp {
    my ($file) = @_;
    my $xml = read_file($file);
    my $count = ($xml =~ s{(<dimen name="[^"]+">)(-?[0-9.]+)px(</dimen>)}{
        my ($open, $px, $close) = ($1, $2, $3);
        my $dp = sprintf('%.6f', $px / 3); $dp =~ s/0+$//; $dp =~ s/\.$/.0/; "$open${dp}dp$close"
    }ge);
    open my $output, '>', $file or die "$file: $!";
    print {$output} $xml;
    close $output or die "$file: $!";
    return $count;
}

if ($apk eq 'AospFrameworkResOverlay') {
    my $stock = read_file("$ENV{HYOS_STOCK_VALUES}/arrays.xml");
    for my $name (qw(config_autoBrightnessLevels config_autoBrightnessDisplayValuesNits)) {
        my ($values) = $stock =~ m{<(?:array|integer-array) name="\Q$name\E">(.*?)</(?:array|integer-array)>}s;
        defined $values or die "Stock resource missing: $name\n";
        replace("$folder/arrays.xml", $name, $values);
    }
    # In the donor this alternative array has 133 entries and a 0..16383 scale.
    # The physical curve in nits is the Samsung reference. The resource is kept
    # empty to prevent the common overlay from reintroducing another legacy array.
    my $arrays = "$folder/arrays.xml";
    replace($arrays, 'config_autoBrightnessLcdBacklightValues', '')
        unless read_file($arrays) =~ m{<(?:array|integer-array) name="config_autoBrightnessLcdBacklightValues"\s*/>};
    my $dimensions = read_file("$ENV{HYOS_STOCK_VALUES}/dimens.xml");
    for my $name (qw(config_screenBrightnessSettingDefaultFloat config_screenBrightnessDimFloat)) {
        my ($value) = $dimensions =~ m{<dimen name="\Q$name\E">([^<]+)</dimen>};
        defined $value or die "Stock dimension missing: $name\n";
        replace("$folder/dimens.xml", $name, $value);
    }
    # config_biometric_sensors lists no fingerprint: the LineageOS fingerprint HAL is AIDL (V4), which
    # FingerprintService finds by itself; the HIDL sensor (Samsung vendor, removed 29/11/2026) made it
    # retry fingerprint@2.1 in a loop (~47k NoSuchElementException in 6 min, 27/11/2026). With
    # FACE_UNLOCK=samsung (the stock Samsung face HAL) it lists that HAL, which is HIDL and driven only from
    # this list: sensor 1, modality 8 (face), strength 255 (weak, as on the stock S20+). FACE_UNLOCK=hyos
    # (27/12/2026): the HyOS990 face HAL is AIDL, found by itself too: no entry.
    my $xml;
    my $output;
    # Color modes without BOOSTED (1). The common Xiaomi overlay (FrameworksResCommon_Sys) lists
    # 0, 1, 3, 256..288 and 293. In BOOSTED, ColorDisplayService has SurfaceFlinger apply a
    # saturation matrix of 1.1 (DisplayTransformManager); the Exynos HWC cannot apply a color
    # transform, so every layer fell back to GPU composition (colorTransformHint 1, 98 % client
    # frames, 14 % janky; 27/11/2026). The colors are handled by the mDNIe (IDisplayFeature HAL).
    # With 1 unavailable, ColorDisplayService falls back to the first available mode (NATURAL).
    $xml = read_file($arrays);
    $xml =~ /name="config_availableColorModes"/ and die "config_availableColorModes already exists in the overlay\n";
    my $modes = join '', map { "        <item>$_</item>\n" } 0, 3, 256 .. 288, 293;
    $xml =~ s{</resources>}{    <integer-array name="config_availableColorModes">\n$modes    </integer-array>\n</resources>}
        or die "$arrays: closing </resources> missing\n";
    open $output, '>', $arrays or die "$arrays: $!";
    print {$output} $xml;
    close $output or die "$arrays: $!";
    if (($ENV{HYOS_DEV_FACE_UNLOCK} // '') eq 'samsung') {
        $xml = read_file($arrays);
        $xml =~ /name="config_biometric_sensors"/ and die "config_biometric_sensors already exists in the overlay\n";
        $xml =~ s{</resources>}{    <string-array name="config_biometric_sensors">\n        <item>1:8:255</item>\n    </string-array>\n</resources>}
            or die "$arrays: closing </resources> missing\n";
        open $output, '>', $arrays or die "$arrays: $!";
        print {$output} $xml;
        close $output or die "$arrays: $!";
    }
} elsif ($apk eq 'DevicesAndroidOverlay') {
    my $animation = "$folder/../anim/wallpaper_open_exit.xml";
    my $xml = read_file($animation);
    $xml =~ s/\@android:interpolator\/decelerate_quart/\@*android:interpolator\/decelerate_quart/g;
    open my $output, '>', $animation or die "$animation: $!";
    print {$output} $xml;
    close $output or die "$animation: $!";
    my %dimensions = (
        rounded_corner_radius => '0dp',
        rounded_corner_radius_top => '32dp',
        rounded_corner_radius_bottom => '32dp',
    );
    replace("$folder/dimens.xml", $_, $dimensions{$_}) for sort keys %dimensions;
    # Samsung hole in WQHD+ pixels (half width 29.6, cutout height 77.6) converted with the
    # density of product/Panel density (588 dpi, 3.675 px/dp). It was 9.867/25.867 dp, computed
    # for 480 dpi: at 588 the declared cutout grew to 72x95 px around a 59 px hole.
    replace("$folder/strings.xml", 'config_mainBuiltInDisplayCutout',
        'M 0,0 H -8.054421768707483 V 21.115646258503403 H 8.054421768707483 V 0 H 0 Z @dp');
    px_to_dp("$folder/dimens.xml") == 2 or die "DevicesAndroidOverlay: expected 2 heights in px\n";
    # Status bar height. The donor's 144 px deformed the bar; the height the user approved on the
    # device is 114 px on WQHD+ (38 dp at the old 480 dpi). product/Panel density sets 588 dpi
    # (3.675 px/dp, 441 dpi on FHD+), where 38 dp became 140 px, so the 114 px are pinned as
    # 31 dp (114 px WQHD+, ~85 px FHD+). The Samsung stock (4.648 mm, ~96 px) looked squashed.
    replace("$folder/dimens.xml", $_, '31.0dp') for qw(status_bar_height_default status_bar_height_portrait);
} elsif ($apk eq 'DevicesOverlay') {
    # In the Samsung SystemUI, this dimension references
    # android:dimen/preference_breadcrumbs_padding_end_material (24 dp).
    replace("$folder/dimens.xml", 'rounded_corner_content_padding', '24dp');
    px_to_dp("$folder/dimens.xml") == 3 or die "DevicesOverlay: expected 3 dimensions in px\n";
    # Status bar paddings. nezha uses 38 px top and 20 px bottom in a 144 px bar. px_to_dp
    # divides by 3 (480 dpi), which at the 588 dpi of product/Panel density gives 46.5 + 24.5 px:
    # in the 114 px bar that left 43 px for the clock (13.45 dp, ~49 px) and cut the clock and
    # the battery percentage. The nezha proportion is kept for the 114 px bar (x 114/144):
    # 30.1 px and 15.8 px, i.e. 8.19 dp and 4.31 dp at 3.675 px/dp. Checked live on 26/11/2026.
    replace("$folder/dimens.xml", 'status_bar_padding_top', '8.19dp');
    replace("$folder/dimens.xml", 'status_bar_padding_bottom', '4.31dp');
    # Vertical center of the camera used by the dynamic island (DynamicIslandController
    # answers action_back_request_cutout_y to MIUISystemUIPlugin). The donor value
    # (81 px, 27 dp) is the nezha's. The Samsung stock declares the hole in
    # SEC_FLOATING_FEATURE_LOCKSCREEN_CONFIG_PUNCHHOLE_VI = pos:0.5:0.01875:
    # 0.01875 x 3200 = 60 px on WQHD+ (480 dpi) and x 2400 = 45 px on FHD+
    # (360 dpi), that is, 20 dp at both resolutions at 480 dpi. product/Panel density sets
    # 588 dpi (441 on FHD+), where 60 px and 45 px are both 16.33 dp; 20 dp put the island
    # about 13 px below the hole.
    replace("$folder/dimens.xml", 'cut_out_center_y', '16.33dp');
} else {
    die "Unknown overlay: $apk\n";
}
