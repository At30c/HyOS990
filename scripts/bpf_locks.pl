#!/usr/bin/env perl
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: map of the kernel version locks of the Android 17 (HyperOS) network BPF, for one kernel version.
# By At30c. The locks and the edits come from docs/bpf-kernel-419.md (base: tethering_legacy of
# At30c/ShitStockModOrSomething). Only reads; the module system/BPF on kernel 4.19 makes the edits.
#
# Usage: perl scripts/bpf_locks.pl EXTRACTION KERNEL
#   EXTRACTION  HyperOS extraction (out/extract/hyperos/<device>/<version>) or a tethering .apex/.capex
#   KERNEL      version the loader sees, for example 4.14.357. The LineageOS kernels of the Exynos 990 and
#               9611 answer 5.10.x to netbpfload, bpfloader and netd (kernel/sys.c), so use 5.10.200 there.
# Needs unzip and debugfs.
use strict; use warnings; use File::Temp qw(tempdir);
my ($src, $kernel) = @ARGV; die "Usage: perl scripts/bpf_locks.pl EXTRACTION KERNEL\n" unless defined $kernel && $kernel =~ /^(\d+)\.(\d+)(?:\.(\d+))?$/;
my $kver = $1 << 24 | $2 << 16 | ($3 // 0); my $api = 3700;
if (-d $src) { my @a = glob("$src/fs/system/system/apex/com.android.tethering.*"); die "Error: one tethering APEX expected in $src\n" unless @a == 1; $src = $a[0] }
my $w = tempdir(CLEANUP => 1);
sub run { system('bash', '-c', $_[0], '_', @_[1 .. $#_]) }
run('unzip -p "$1" original_apex > "$2/o.apex" 2>/dev/null; [ -s "$2/o.apex" ] || cp -- "$1" "$2/o.apex"; unzip -p "$2/o.apex" apex_payload.img > "$2/p.img"', $src, $w);
sub body { my $p = shift; (my $f = $p) =~ s{/}{_}g; run('debugfs -R "dump $1 $2" "$3" 2>/dev/null', $p, "$w/$f", "$w/p.img"); local $/; open my $h, '<:raw', "$w/$f" or die "Error: $p missing from the APEX\n"; my $d = <$h>; die "Error: $p missing from the APEX\n" unless defined $d; $d }
sub v { sprintf '%d.%d', $_[0] >> 24, $_[0] >> 16 & 255 }
# file, lock, first kernel that passes, bytes before, bytes after, occurrences
my @locks = (
    ['/bin/netbpfload', 'Android V', 0x04130000, '4801005409000014a1fffff0', '4801005429010034a1fffff0', 1],
    ['/bin/netbpfload', '25Q2', 0x05040000, '680100542b83443909000014a1fffff0', '680100542b8344392b010036a1fffff0', 1],
    ['/bin/netbpfload', '25Q4', 0x050a0000, '6a0800904a91443906000014a1fffff0', '6a0800904a914439ca000036a1fffff0', 1],
    ['/bin/netbpfload', '26Q4 (off on Android 17)', 0x050f0000, '6808009008a1443909000014a1fffff0', '6808009008a1443928010036a1fffff0', 1],
    ['/lib64/libnetd_updatable.so', 'Android V', 0x04130000, 'a809005408b340394b000014e0830191', 'a809005408b3403968090036e0830191', 1],
    ['/lib64/libnetd_updatable.so', '25Q2', 0x05040000, '680000f00871403934000014e0830191', '680000f00871403988060036e0830191', 1],
);
print "Kernel seen by the loader: $kernel\n\nVersion locks:\n";
for (@locks) {
    my ($f, $n, $min, $after, $before, $count) = @$_; s/ //g for $before, $after;
    my $d = body($f); my ($p, $i, @o) = (pack('H*', $before), 0);
    while (($i = index $d, $p, $i) >= 0) { push @o, sprintf '0x%x', $i++ }
    my $s = $kver >= $min ? 'passes' : @o == $count ? 'BLOCKS, edit known' : 'BLOCKS, pattern not found (other build: disassemble again)';
    printf "  %-30s %-26s needs %-5s %s\n", $f, $n, v($min), $s;
    print "      at @o: $before -> $after\n" if $kver < $min && @o == $count;
}
sub records { # name, section, kernel and API windows of every program and map of an object
    my $b = shift; my $off = unpack 'Q<', substr $b, 40, 8; my ($es, $n, $sx) = unpack 'vvv', substr $b, 58, 6; my @s;
    for my $i (0 .. $n - 1) { my $r = substr $b, $off + $i * $es, $es; push @s, [unpack('VV', $r), unpack('Q<Q<V', substr $r, 24, 20)] }
    my $str = sub { substr($b, $_[0], 256) =~ /^([^\0]*)/; $1 }; my @k = map { $str->($s[$sx][2] + $_->[0]) } @s; my (@sym, @r);
    for my $t (grep { $_->[1] == 2 } @s) { for (my $p = 0; $p < $t->[3]; $p += 24) { my ($nm, $sh, $v) = unpack 'Vx2vQ<', substr $b, $t->[2] + $p, 16; push @sym, [$str->($s[$t->[4]][2] + $nm), $sh, $v] } }
    for my $c (['.android_progs', 180, 4], ['.android_maps', 192, 10]) {
        my ($i) = grep { $k[$_] eq $c->[0] } 0 .. $#k; next unless defined $i; my %n = map { $_->[2] => $_->[0] } grep { $_->[1] == $i && $_->[0] } @sym;
        for (my $p = 0; $p + $c->[1] <= $s[$i][3]; $p += $c->[1]) {
            my @f = unpack 'V*', substr $b, $s[$i][2] + $p, $c->[1]; my $q = $c->[2]; my $nm = $n{$p} // "record $p"; $nm =~ s/_def$//;
            my ($kmin, $kmax, $amin, $amax) = $q == 4 ? @f[4, 5, 7, 8] : (@f[10, 11], @f[8, 9]);
            push @r, [$nm, $c->[0] =~ /progs/ ? 'program' : 'map', $kmin, $kmax || 0xffffffff, $amin, $amax];
        }
    }
    @r;
}
for my $o (qw(netd.o netd@funcs.o offload.o clatd.o dscpPolicy.o osrtpPolicy.o)) {
    my (%all, %ok, @maps);
    for (records(body("/etc/bpf/mainline/$o"))) {
        my ($n, $t, $k0, $k1, $a0, $a1) = @$_; my $fit = $kver >= $k0 && $kver < $k1 && $api >= $a0 && $api < $a1;
        if ($t eq 'map') { push @maps, "$n (" . v($k0) . ')' unless $fit; next }
        (my $g = $n) =~ s/_(?:opt)?\d+_\d+(?:_(?:[tuv]|\d\dq\d))?$//; $all{$g} //= []; push @{$all{$g}}, $n; push @{$ok{$g}}, $n if $fit;
    }
    my @miss = grep { !$ok{$_} } sort keys %all;
    printf "\n%s: %d of %d programs have a variant for this kernel\n", $o, scalar(keys %ok), scalar keys %all;
    print "  no variant: $_ (has: @{$all{$_}})\n" for @miss; print "  map left out: $_\n" for @maps;
}
print "\nservice-connectivity.jar: the ringbuf consumers need the 5.10 maps above", ($kver >= 0x050a0000 ? ' (present)' : '; disable them (the module does)'), "\n";
