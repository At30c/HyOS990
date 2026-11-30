#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: signature permission allowlist for the Xiaomi apps in product/data-app (30/11/2026).
#
# The HyperOS apps preinstalled in product/data-app (MIUISoundRecorderTargetSdk30, MIUIScreenRecorder,
# MIUIDeskClock, MIUINotes...) are copied to /data/app on first boot, so they are not system apps.
# They are signed with the platform certificate, but since Android 15 the permission policy
# (AppIdPermissionPolicy.shouldGrantPermissionBySignature, flag signature_permission_allowlist_enabled)
# only grants a signature permission to such an app if it is in a <signature-permissions> allowlist
# of SystemConfig, or if the HyperOS hook AccessCheckingServiceStub.isExceptionsForPackage says so.
# That hook (miui-services AccessCheckingServiceImpl -> CloudExceptionsManager) reads the package
# list from the Xiaomi cloud configuration "CloudExceptionsConfig", which never arrives on this
# port. Result on the device: "Signature permission android.permission.CAPTURE_AUDIO_OUTPUT for
# package com.android.soundrecorder (/data/app/MIUISoundRecorderTargetSdk30) not in signature
# permission allowlist" for 21 apps, and the recorder failing with "AIRecorder: permission:
# android.permission.CAPTURE_AUDIO_OUTPUT, not granted yet!" / "startRecording fail, code is -3".
#
# This module writes product/etc/permissions/signature-permissions-hyos-data-app.xml with one
# <signature-permissions package="..."> block per data-app APK signed with the same certificate as
# system/framework/framework-res.apk (the platform), listing every permission name of its
# manifest. The allowlist only matters for signature permissions of platform-signed apps, so an
# extra name (declared or non-signature) changes nothing. Apps with another certificate are left
# out (they would never pass the signature check anyway).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$ROOT/scripts/dependencies.sh"
hyos_check_dependencies apk check-deps 2>/dev/null || hyos_check_dependencies apk check-deps
p=$HYOS_PARTITION_DIR
fw="$HYOS_PORT_DIR/system/system/framework/framework-res.apk"
[[ -f $fw ]] || fail "framework-res.apk missing: $fw"
out="$p/etc/permissions/signature-permissions-hyos-data-app.xml"
[[ ! -e $out ]] || fail "$out already exists (applied twice?)"
cert() { apksigner verify --print-certs "$1" 2>/dev/null | awk '/certificate SHA-256 digest/ { print $NF; exit }'; }
platform=$(cert "$fw")
[[ $platform =~ ^[0-9a-f]{64}$ ]] || fail 'could not read the platform certificate.'

# Permission-like strings of the binary AndroidManifest.xml (string pool of the AXML chunk).
manifest_names() {
    unzip -p "$1" AndroidManifest.xml | perl -e '
        binmode STDIN; local $/; my $d = <STDIN>;
        length($d) > 16 && unpack("v", $d) == 3 or die "not a binary XML\n";
        my $o = unpack("v", substr($d, 2, 2));
        my ($type, $hsize, undef, $count, undef, $flags, $start) = unpack("v v V V V V V", substr($d, $o, 28));
        $type == 1 or die "no string pool\n";
        my $utf8 = $flags & 0x100;
        for my $i (0 .. $count - 1) {
            my $p = $o + $start + unpack("V", substr($d, $o + $hsize + 4 * $i, 4));
            my $s;
            if ($utf8) {
                my $n = ord(substr($d, $p, 1)); $p += ($n & 0x80) ? 2 : 1;
                my $b = ord(substr($d, $p, 1)); if ($b & 0x80) { $b = (($b & 0x7f) << 8) | ord(substr($d, $p + 1, 1)); $p += 2 } else { $p++ }
                $s = substr($d, $p, $b);
            } else {
                my $n = unpack("v", substr($d, $p, 2)); $p += 2;
                if ($n & 0x8000) { $n = (($n & 0x7fff) << 16) | unpack("v", substr($d, $p, 2)); $p += 2 }
                $s = join "", map { chr } unpack("v*", substr($d, $p, 2 * $n));
            }
            print "$s\n" if $s =~ /^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)*\.permission\.[A-Za-z0-9_.]+$/;
        }' | LC_ALL=C sort -u
}

mkdir -p "$p/etc/permissions"
tmp=$(mktemp); trap 'rm -f -- "$tmp"' EXIT
apps=0
shopt -s nullglob
for apk in "$p"/data-app/*/*.apk; do
    [[ $(cert "$apk") == "$platform" ]] || { printf -- '- %s: not platform-signed, skipped\n' "${apk#$p/}" >&2; continue; }
    pkg=$(unzip -p "$apk" AndroidManifest.xml | perl -e '
        binmode STDIN; local $/; my $d = <STDIN>;
        # The package attribute is a raw string value; take it from the string pool by the
        # "manifest" start element: walk the chunks after the pool.
        my $o = unpack("v", substr($d, 2, 2)); my $pool = $o;
        my ($t, $hs, $sz, $count, undef, $flags, $start) = unpack("v v V V V V V", substr($d, $o, 28));
        my $utf8 = $flags & 0x100; my @s;
        for my $i (0 .. $count - 1) {
            my $p = $o + $start + unpack("V", substr($d, $o + $hs + 4 * $i, 4));
            if ($utf8) { my $n = ord(substr($d,$p,1)); $p += ($n & 0x80) ? 2 : 1; my $b = ord(substr($d,$p,1));
                if ($b & 0x80) { $b = (($b & 0x7f) << 8) | ord(substr($d,$p+1,1)); $p += 2 } else { $p++ } push @s, substr($d,$p,$b) }
            else { my $n = unpack("v", substr($d,$p,2)); $p += 2; push @s, join "", map { chr } unpack("v*", substr($d,$p,2*$n)) }
        }
        $o += $sz;
        while ($o < length $d) {
            my ($ct, $chs, $csz) = unpack("v v V", substr($d, $o, 8));
            if ($ct == 0x102) {
                my ($ns, $name, $as, $asz, $ac) = unpack("V V v v v", substr($d, $o + 16, 14));
                if ($s[$name] eq "manifest") {
                    for my $a (0 .. $ac - 1) {
                        my ($ans, $an, $raw) = unpack("V V V", substr($d, $o + 16 + $as + $a * $asz, 12));
                        if ($s[$an] eq "package") { print $s[$raw]; exit }
                    }
                }
            }
            $o += $csz;
        }')
    [[ $pkg =~ ^[A-Za-z][A-Za-z0-9_]*(\.[A-Za-z0-9_]+)+$ ]] || fail "package name not found in ${apk#$p/}"
    names=$(manifest_names "$apk")
    [[ -n $names ]] || continue
    {
        printf '    <signature-permissions package="%s">\n' "$pkg"
        while IFS= read -r n; do printf '        <permission name="%s"/>\n' "$n"; done <<< "$names"
        printf '    </signature-permissions>\n'
    } >> "$tmp"
    apps=$((apps + 1))
    printf -- '- %s (%s): %s names\n' "$pkg" "${apk#$p/}" "$(wc -l <<< "$names")" >&2
done
(( apps > 0 )) || fail 'no platform-signed APK in product/data-app.'
grep -q '"com.android.soundrecorder"' "$tmp" && grep -A200 '"com.android.soundrecorder"' "$tmp" |
    sed '/<\/signature-permissions>/q' | grep -q 'android.permission.CAPTURE_AUDIO_OUTPUT' ||
    fail 'sound recorder without CAPTURE_AUDIO_OUTPUT in the allowlist.'
{
    printf '<?xml version="1.0" encoding="utf-8"?>\n'
    printf '<!-- HyOS990: signature permission allowlist of the platform-signed Xiaomi apps in\n'
    printf '     product/data-app (generated by port/product/Signature permission allowlist). -->\n'
    printf '<permissions>\n'
    cat "$tmp"
    printf '</permissions>\n'
} > "$out"
chmod 0644 "$out"
printf -- '- signature permission allowlist: %d apps\n' "$apps" >&2
