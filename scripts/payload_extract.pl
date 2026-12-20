#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: reads the payload.bin of a full A/B OTA package (HyperOS "Recovery" ZIP) and writes its
# partitions. By At30c, GPL-3.0-or-later. Format: AOSP system/update_engine, update_metadata.proto
# (payload: "CrAU", version, manifest size, metadata signature size, manifest, signature, data).
#
# Usage: payload_extract.pl list FILE               name, bytes, dynamic|physical (tab separated)
#        payload_extract.pl extract FILE DIR NAME...  DIR/NAME.img, checked against the manifest SHA-256
#   FILE is the ZIP (payload.bin stored, as update_engine requires) or payload.bin itself.
#   HYOS_JOBS: parallel readers (default: the number of CPUs). Only full payloads are accepted.
use strict; use warnings; use Fcntl qw(SEEK_SET O_RDONLY O_RDWR);
$SIG{PIPE} = 'DEFAULT';
sub fail { print STDERR "Error: @_\n"; exit 1 }
my ($action, $file, $dir, @want) = @ARGV;
fail 'usage: payload_extract.pl list FILE | extract FILE DIR NAME...'
    unless defined $file && ($action eq 'list' || ($action eq 'extract' && defined $dir && @want));
sysopen(my $in, $file, O_RDONLY) or fail "$file: $!";
my $size = -s $in;
sub at { # at HANDLE, OFFSET, LENGTH
    my ($h, $o, $n) = @_; my $b = '';
    sysseek($h, $o, SEEK_SET) // fail "seek: $!";
    while (length $b < $n) { my $r = sysread($h, $b, $n - length $b, length $b); fail "short read at $o" unless $r }
    return $b;
}

# Start of the payload: 0 for payload.bin, or its stored entry in the ZIP (zip64 aware).
sub payload_start {
    return 0 if at($in, 0, 4) eq 'CrAU';
    my $n = $size < 70000 ? $size : 70000; my $tail = at($in, $size - $n, $n);
    my $e = rindex $tail, "PK\x05\x06"; fail "$file is neither a ZIP nor a payload" if $e < 0;
    my ($cn, $co) = unpack 'VV', substr($tail, $e + 12, 8);
    my $l = rindex $tail, "PK\x06\x07";
    if ($l >= 0) { my $r = at($in, unpack('Q<', substr($tail, $l + 8, 8)), 56); ($cn, $co) = unpack 'Q<Q<', substr($r, 40, 16) }
    my $c = at($in, $co, $cn);
    for (my $p = 0; $p + 46 <= length $c;) {
        fail 'invalid ZIP directory' unless substr($c, $p, 4) eq "PK\x01\x02";
        my ($m) = unpack 'v', substr($c, $p + 10, 2);
        my ($cs, $us, $fl, $el, $cl) = unpack 'VVvvv', substr($c, $p + 20, 14);
        my $off = unpack 'V', substr($c, $p + 42, 4); my $x = substr($c, $p + 46 + $fl, $el);
        if (substr($c, $p + 46, $fl) eq 'payload.bin') {
            fail 'payload.bin is compressed in the ZIP' if $m;
            for (my $q = 0; $q + 4 <= length $x;) {
                my ($id, $len) = unpack 'vv', substr($x, $q, 4);
                if ($id == 1) {
                    my @v = unpack 'Q<*', substr($x, $q + 4, $len);
                    shift @v if $us == 0xffffffff; shift @v if $cs == 0xffffffff; $off = shift @v if $off == 0xffffffff;
                }
                $q += 4 + $len;
            }
            my ($nl, $xl) = unpack 'vv', substr(at($in, $off, 30), 26, 4);
            return $off + 30 + $nl + $xl;
        }
        $p += 46 + $fl + $el + $cl;
    }
    fail "payload.bin missing from $file";
}

sub fields { # protobuf message -> [field, value]...
    my ($b, $p, @r) = (shift, 0);
    my $varint = sub { my ($v, $s) = (0, 0); while (1) { fail 'truncated manifest' if $p >= length $b; my $c = ord substr $b, $p++, 1; $v |= ($c & 127) << $s; return $v if $c < 128; $s += 7 } };
    while ($p < length $b) {
        my $t = $varint->(); my ($f, $w) = ($t >> 3, $t & 7);
        if ($w == 0) { push @r, [$f, $varint->()] }
        elsif ($w == 2) { my $l = $varint->(); push @r, [$f, substr($b, $p, $l)]; $p += $l }
        elsif ($w == 1) { $p += 8 } elsif ($w == 5) { $p += 4 } else { fail 'invalid manifest' }
    }
    return @r;
}
sub first { my ($n, @f) = @_; for (@f) { return $_->[1] if $_->[0] == $n } return undef }

my $start = payload_start();
my ($magic, $version, $msize, $sigsize) = unpack 'a4Q>Q>N', at($in, $start, 24);
fail 'not an update_engine payload (version 2)' unless $magic eq 'CrAU' && $version == 2;
my @m = fields(at($in, $start + 24, $msize)); my $data = $start + 24 + $msize + $sigsize;
my $block = first(3, @m) // 4096; my (@order, %part, %dynamic);
for (@m) {
    if ($_->[0] == 13) { # PartitionUpdate: 1 name, 6 old info, 7 new info, 8 operations
        my @f = fields($_->[1]); my $n = first(1, @f); my @i = fields(first(7, @f) // '');
        fail "invalid partition name" unless $n =~ /^[a-z0-9_]+\z/;
        push @order, $n;
        $part{$n} = { size => first(1, @i) // 0, hash => unpack('H*', first(2, @i) // ''), ops => [map { $_->[1] } grep { $_->[0] == 8 } @f] };
    } elsif ($_->[0] == 15) { # DynamicPartitionMetadata: 1 groups (3 partition names)
        for my $g (grep { $_->[0] == 1 } fields($_->[1])) { $dynamic{$_->[1]} = 1 for grep { $_->[0] == 3 } fields($g->[1]) }
    }
}
if ($action eq 'list') {
    printf "%s\t%d\t%s\n", $_, $part{$_}{size}, $dynamic{$_} ? 'dynamic' : 'physical' for @order;
    exit 0;
}

# InstallOperation: 1 type, 2 data_offset, 3 data_length, 6 dst_extents (1 start, 2 blocks).
my %tool = (1 => 'bzip2', 8 => 'xz', 14 => 'zstd'); my %plain = (0 => 1, 6 => 1, 7 => 1); my @jobs;
for my $n (@want) {
    my $p = $part{$n} or fail "partition $n missing from the payload";
    open my $o, '>', "$dir/$n.img" or fail "$dir/$n.img: $!"; truncate $o, $p->{size} or fail "truncate: $!"; close $o;
    for my $raw (@{$p->{ops}}) {
        my @f = fields($raw); my $t = first(1, @f) // 0;
        fail "$n: operation type $t needs an older build; only full packages are supported" unless $plain{$t} || $tool{$t};
        next if $t == 6 || $t == 7; # ZERO, DISCARD: the new file is already zero
        my @e = map { my @x = fields($_->[1]); [(first(1, @x) // 0) * $block, (first(2, @x) // 0) * $block] } grep { $_->[0] == 6 } @f;
        push @jobs, [$n, $t, $data + (first(2, @f) // 0), first(3, @f) // 0, \@e];
    }
}
{ my %need = map { $_->[1] => 1 } @jobs; for my $t (grep { $tool{$_} } keys %need) {
    fail "$tool{$t} is needed by this payload and is not installed" unless grep { -x "$_/$tool{$t}" } split /:/, $ENV{PATH};
} }
my $cpus = $ENV{HYOS_JOBS} || do { my $c = `nproc`; chomp $c; $c } || 1;
my %kids;
for my $k (0 .. $cpus - 1) {
    my $pid = fork // fail "fork: $!"; if ($pid) { $kids{$pid} = 1; next }
    sysopen(my $src, $file, O_RDONLY) or fail "$file: $!"; my %out; my $tmp = "$dir/.op.$k";
    for (my $j = $k; $j < @jobs; $j += $cpus) {
        my ($n, $t, $off, $len, $ext) = @{$jobs[$j]}; my $d = at($src, $off, $len);
        if ($tool{$t}) {
            open my $w, '>:raw', $tmp or fail "$tmp: $!"; print $w $d; close $w or fail "$tmp: $!";
            open my $r, '-|:raw', $tool{$t}, '-dc', '--', $tmp or fail "$tool{$t}: $!";
            local $/; $d = <$r>; close $r or fail "$n: $tool{$t} failed";
        }
        unless ($out{$n}) { sysopen($out{$n}, "$dir/$n.img", O_RDWR) or fail "$n.img: $!" }
        my $at = 0;
        for (@$ext) {
            my ($o, $l) = @$_; $l = length($d) - $at if $at + $l > length $d;
            sysseek($out{$n}, $o, SEEK_SET) // fail "seek: $!";
            while ($l > 0) { my $w = syswrite($out{$n}, $d, $l, $at) or fail "$n.img: $!"; $at += $w; $l -= $w }
        }
        fail "$n: operation larger than its extents" if $at < length $d;
    }
    unlink $tmp; exit 0;
}
my $bad = 0; while (%kids) { my $p = wait; last if $p < 0; delete $kids{$p}; $bad ||= $? } exit 1 if $bad;
for my $n (@want) {
    open my $h, '-|', 'sha256sum', '--', "$dir/$n.img" or fail "sha256sum: $!"; my ($got) = split ' ', scalar <$h>; close $h;
    fail "$n.img: SHA-256 $got differs from the manifest ($part{$n}{hash})" unless $got eq $part{$n}{hash};
}
