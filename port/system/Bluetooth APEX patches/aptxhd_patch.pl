#!/usr/bin/perl
# HyOS990: turns on the aptX HD source codec of the HyperOS Bluetooth app without Qualcomm split A2DP.
# A2dpCodecConfig.assignCodecConfigPriorities() reads the aptX HD priority only when
# AdapterService.isSplitA2DPSourceAPTXHD() (a Qualcomm controller feature bit) is true; otherwise it
# leaves -1 (disabled), although the stack has the AOSP aptX HD software encoder. The call and its
# move-result (8 bytes) become "const/4 vX, 0x1" and three nops, in place: classes.dex is stored in
# the APK, so the file keeps its size and layout. The dex checksum and SHA-1 and the zip CRC-32 (local
# header and central directory) are updated; the APK signing block is left as is.
# Usage: aptxhd_patch.pl IN.apk OUT.apk
use strict;
use warnings;
use Compress::Zlib qw(crc32 adler32);
use Digest::SHA qw(sha1);

my ($in, $out) = @ARGV;
die "usage: $0 IN.apk OUT.apk\n" unless defined $out;
open(my $fh, '<:raw', $in) or die "$in: $!\n";
my $apk = do { local $/; <$fh> };
close $fh;

# Zip: end of central directory, then the classes.dex entry.
my $eocd = rindex($apk, "PK\x05\x06");
die "no end of central directory\n" if $eocd < 0;
my ($cd_entries, $cd_size, $cd_off) = unpack('x10 v V V', substr($apk, $eocd, 22));
my ($cd_pos, $lh_off, $dex_size, $cd_crc_pos);
my $p = $cd_off;
for (1 .. $cd_entries) {
    die "bad central directory\n" unless substr($apk, $p, 4) eq "PK\x01\x02";
    my ($method, $crc, $csize, $usize, $nlen, $xlen, $clen, $loff) =
        unpack('x10 v x4 V V V v v v x8 V', substr($apk, $p, 46));
    my $name = substr($apk, $p + 46, $nlen);
    if ($name eq 'classes.dex') {
        die "classes.dex is compressed\n" unless $method == 0 && $csize == $usize;
        ($lh_off, $dex_size, $cd_crc_pos) = ($loff, $usize, $p + 16);
    }
    $p += 46 + $nlen + $xlen + $clen;
}
die "classes.dex not found\n" unless defined $lh_off;
die "bad local header\n" unless substr($apk, $lh_off, 4) eq "PK\x03\x04";
my ($lnlen, $lxlen) = unpack('v v', substr($apk, $lh_off + 26, 4));
my $dex_off = $lh_off + 30 + $lnlen + $lxlen;
my $dex = substr($apk, $dex_off, $dex_size);
die "not a dex file\n" unless substr($dex, 0, 4) eq "dex\n";

# Dex tables (all little endian).
my ($string_ids_size, $string_ids_off, $type_ids_size, $type_ids_off) = unpack('V V V V', substr($dex, 56, 16));
my ($method_ids_size, $method_ids_off) = unpack('V V', substr($dex, 88, 8));
sub uleb { my ($d, $o) = @_; my ($r, $s) = (0, 0); while (1) { my $b = ord(substr($d, $o++, 1)); $r |= ($b & 0x7f) << $s; $s += 7; last unless $b & 0x80; } return ($r, $o); }
sub str_at {
    my $i = shift;
    my $o = unpack('V', substr($dex, $string_ids_off + 4 * $i, 4));
    my (undef, $s) = uleb($dex, $o);
    my $e = index($dex, "\0", $s);
    return substr($dex, $s, $e - $s);
}
sub find_string {   # string_ids are sorted
    my $want = shift;
    my ($lo, $hi) = (0, $string_ids_size - 1);
    while ($lo <= $hi) {
        my $mid = int(($lo + $hi) / 2);
        my $c = str_at($mid) cmp $want;
        return $mid if $c == 0;
        if ($c < 0) { $lo = $mid + 1 } else { $hi = $mid - 1 }
    }
    return -1;
}
my $name_idx = find_string('isSplitA2DPSourceAPTXHD');
my $cls_str = find_string('Lcom/android/bluetooth/btservice/AdapterService;');
die "names not found in the dex\n" if $name_idx < 0 || $cls_str < 0;
my $cls_type = -1;
for my $t (0 .. $type_ids_size - 1) {
    if (unpack('V', substr($dex, $type_ids_off + 4 * $t, 4)) == $cls_str) { $cls_type = $t; last }
}
die "AdapterService type not found\n" if $cls_type < 0;
my $midx = -1;
for my $m (0 .. $method_ids_size - 1) {
    my ($c, undef, $n) = unpack('v v V', substr($dex, $method_ids_off + 8 * $m, 8));
    if ($c == $cls_type && $n == $name_idx) { $midx = $m; last }
}
die "AdapterService.isSplitA2DPSourceAPTXHD not referenced\n" if $midx < 0 || $midx > 0xffff;

# invoke-virtual {vC}, method  (6e 10 idx C0) + move-result vX (0a X): exactly one call site.
my $pat = qr/\x6e\x10\Q${\ pack('v', $midx)}\E([\x00-\x0f])\x00\x0a([\x00-\xff])/s;
my @hits;
while ($dex =~ /$pat/g) { push @hits, [pos($dex) - 8, ord($2)] }
die scalar(@hits) . " call site(s) of isSplitA2DPSourceAPTXHD, expected 1\n" unless @hits == 1;
my ($at, $reg) = @{$hits[0]};
die "result register v$reg does not fit const/4\n" if $reg > 15;
substr($dex, $at, 8) = pack('C C', 0x12, 0x10 | $reg) . "\0" x 6;   # const/4 vX, 0x1; nop x3

# Dex SHA-1 (bytes 32..end) and Adler-32 (bytes 12..end).
substr($dex, 12, 20) = sha1(substr($dex, 32));
substr($dex, 8, 4) = pack('V', adler32(substr($dex, 12)));
substr($apk, $dex_off, $dex_size) = $dex;
my $crc = crc32($dex);
substr($apk, $lh_off + 14, 4) = pack('V', $crc);
substr($apk, $cd_crc_pos, 4) = pack('V', $crc);

open(my $oh, '>:raw', $out) or die "$out: $!\n";
print $oh $apk;
close($oh) or die "$out: $!\n";
printf STDERR "aptX HD: call site at dex offset 0x%x (method %d), result v%d forced to 1\n", $at, $midx, $reg;
