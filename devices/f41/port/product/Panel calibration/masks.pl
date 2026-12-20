# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: screen corner masks of the HyperOS SystemUI (DevicesOverlay screen_round_corner_*.png) for a
# panel with plain round corners and a cutout given as an Android cutout path in pixels. Black opaque where
# the panel shows nothing (outside the corners, inside the cutout), transparent elsewhere; 4x4 subsamples.
# Usage: masks.pl OUTDIR WIDTH TOP_HEIGHT BOTTOM_HEIGHT TOP_RADIUS BOTTOM_RADIUS 'CUTOUT_PATH_PX'
use strict;
use warnings;
use Compress::Zlib;

my ($out, $W, $HT, $HB, $RT, $RB, $path) = @ARGV;
die "usage\n" unless defined $path;

# Cutout path (M, L, H, V, C, Z and their relative forms), flattened; x = 0 is the display center.
my @poly; my ($cx, $cy, $sx, $sy) = (0, 0, 0, 0);
my @t = $path =~ /([MmLlHhVvCcZz])|(-?\d*\.?\d+(?:e-?\d+)?)/g;
my @tok = grep { defined } @t; my $cmd = '';
sub num { my $v = shift @tok; die "number expected\n" unless defined $v && $v !~ /^[A-Za-z]$/; return $v; }
while (@tok) {
    $cmd = shift @tok if $tok[0] =~ /^[A-Za-z]$/;
    my $rel = $cmd eq lc $cmd;
    if ($cmd =~ /[Mm]/) { my ($x, $y) = (num(), num()); ($cx, $cy) = $rel ? ($cx + $x, $cy + $y) : ($x, $y); ($sx, $sy) = ($cx, $cy); push @poly, [$cx, $cy]; $cmd = $rel ? 'l' : 'L'; }
    elsif ($cmd =~ /[Ll]/) { my ($x, $y) = (num(), num()); ($cx, $cy) = $rel ? ($cx + $x, $cy + $y) : ($x, $y); push @poly, [$cx, $cy]; }
    elsif ($cmd =~ /[Hh]/) { my $x = num(); $cx = $rel ? $cx + $x : $x; push @poly, [$cx, $cy]; }
    elsif ($cmd =~ /[Vv]/) { my $y = num(); $cy = $rel ? $cy + $y : $y; push @poly, [$cx, $cy]; }
    elsif ($cmd =~ /[Cc]/) {
        my @p = map { num() } 1 .. 6;
        if ($rel) { $p[$_] += ($_ % 2 ? $cy : $cx) for 0 .. 5; }
        my ($x0, $y0) = ($cx, $cy);
        for my $i (1 .. 32) { my $s = $i / 32; my $u = 1 - $s;
            push @poly, [$u**3*$x0 + 3*$u*$u*$s*$p[0] + 3*$u*$s*$s*$p[2] + $s**3*$p[4], $u**3*$y0 + 3*$u*$u*$s*$p[1] + 3*$u*$s*$s*$p[3] + $s**3*$p[5]]; }
        ($cx, $cy) = @p[4, 5];
    }
    elsif ($cmd =~ /[Zz]/) { ($cx, $cy) = ($sx, $sy); push @poly, [$cx, $cy]; $cmd = ''; }
    else { die "unsupported path command $cmd\n"; }
}
$_->[0] += $W / 2 for @poly;
sub in_cutout { my ($x, $y) = @_; my $in = 0;
    for (my $i = 0, my $j = $#poly; $i <= $#poly; $j = $i++) {
        my ($xi, $yi, $xj, $yj) = (@{$poly[$i]}, @{$poly[$j]});
        $in = !$in if (($yi > $y) != ($yj > $y)) && ($x < ($xj - $xi) * ($y - $yi) / ($yj - $yi) + $xi);
    } return $in; }
sub outside_corner { my ($x, $y, $r, $w) = @_; my $dx = $x < $r ? $r - $x : $x > $w - $r ? $x - ($w - $r) : 0;
    my $dy = $y < $r ? $r - $y : 0; return ($dx > 0 && $dy > 0 && $dx * $dx + $dy * $dy > $r * $r); }

sub mask { my ($w, $h, $r, $cut) = @_; my @a;
    for my $y (0 .. $h - 1) { for my $x (0 .. $w - 1) { my $n = 0;
        for my $sy (0 .. 3) { for my $sxx (0 .. 3) { my ($px, $py) = ($x + ($sxx + .5) / 4, $y + ($sy + .5) / 4);
            $n++ if outside_corner($px, $py, $r, $w) || ($cut && in_cutout($px, $py)); } }
        $a[$y][$x] = int($n * 255 / 16 + .5); } }
    return \@a; }
sub rot { my ($a, $k) = @_; my $h = @$a; my $w = @{$a->[0]}; my @b;
    for my $y (0 .. $h - 1) { for my $x (0 .. $w - 1) { my $v = $a->[$y][$x];
        if ($k == 90) { $b[$w - 1 - $x][$y] = $v } elsif ($k == 180) { $b[$h - 1 - $y][$w - 1 - $x] = $v } else { $b[$x][$h - 1 - $y] = $v } } }
    return \@b; }
sub png { my ($f, $a) = @_; my $h = @$a; my $w = @{$a->[0]}; my $raw = '';
    for my $row (@$a) { $raw .= "\0" . join '', map { pack 'C4', 0, 0, 0, $_ } @$row; }
    my $chunk = sub { my ($t, $d) = @_; pack('N', length $d) . $t . $d . pack('N', crc32($t . $d)) };
    open my $o, '>:raw', $f or die "$f: $!";
    print {$o} "\x89PNG\r\n\x1a\n", $chunk->('IHDR', pack('NNCCCCC', $w, $h, 8, 6, 0, 0, 0)), $chunk->('IDAT', compress($raw, 9)), $chunk->('IEND', '');
    close $o; }

my $top = mask($W, $HT, $RT, 1);
my @b = reverse @{mask($W, $HB, $RB, 0)}; my $bottom = \@b;
png("$out/screen_round_corner_top.png", $top);
png("$out/screen_round_corner_bottom.png", $bottom);
for my $k (90, 180, 270) { png("$out/screen_round_corner_top_rot$k.png", rot($top, $k)); png("$out/screen_round_corner_bottom_rot$k.png", rot($bottom, $k)); }
