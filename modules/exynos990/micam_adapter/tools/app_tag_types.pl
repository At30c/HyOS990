#!/usr/bin/env perl
# Extract the camera2 vendor keys declared by the MiuiCamera app (apktool smali tree):
# holder classes call a(Supplier, Class) with Supplier = new la/X(index), and la/X.get()
# is a packed-switch returning the key names. Prints: kind<TAB>name<TAB>java type
# Usage: app_tag_types.pl SMALI_ROOT
use strict; use warnings; use File::Find;
my $root = shift or die "usage: $0 SMALI_ROOT\n";
my (%file);   # class descriptor -> path
find({ no_chdir => 1, wanted => sub { return unless /\.smali$/; my $p = $File::Find::name;
  open my $f, '<', $p or return; my $l = <$f>; close $f;
  $file{$1} = $p if $l && $l =~ /^\.class .*?(L[^;]+;)/; } }, $root);
my %names;   # supplier class -> {index -> name}
sub supplier { my ($c) = @_; return $names{$c} if $names{$c};
  my $p = $file{$c} or return $names{$c} = {};
  open my $f, '<', $p or return $names{$c} = {}; my @l = <$f>; close $f;
  my (%label, %tab, $start, $intab, @order);
  my $cur;
  for my $x (@l) {
    if ($x =~ /^\s*\.packed-switch (-?0x[0-9a-f]+|-?\d+)/) { my $v = $1; $start = $v =~ /0x/ ? hex($v) : $v; $intab = 1; @order = (); next }
    if ($intab) { if ($x =~ /^\s*\.end packed-switch/) { $intab = 0; my $i = $start; $tab{$i++} = $_ for @order; next }
                  push @order, $1 if $x =~ /^\s*(:\w+)/; next }
    if ($x =~ /^\s*packed-switch /) { $cur = ":default"; next }
    if ($x =~ /^\s*(:\w+)\s*$/) { $cur = $1; next }
    if ($x =~ /const-string(?:\/jumbo)? \w+, "([^"]+)"/ && defined $cur) { $label{$cur} //= $1; }
  }
  my %r; $r{$_} = $label{$tab{$_}} for grep { defined $label{$tab{$_}} } keys %tab; $r{default} = $label{":default"} if defined $label{":default"};
  return $names{$c} = \%r;
}
my %kind;    # holder class -> Key kind (from its a() method)
for my $c (keys %file) {
  my $p = $file{$c}; next unless $p =~ m{/la/[A-Za-z0-9]+\.smali$};
  open my $f, '<', $p or next; local $/; my $s = <$f>; close $f;
  next unless $s =~ /\.method .* a\(Ljava\/util\/function\/Supplier;Ljava\/lang\/Class;\)/;
  my $k = $s =~ /CameraCharacteristics\$Key|CameraCharacteristics/ ? 'static'
        : $s =~ /CaptureRequest\$Key/ ? 'request' : $s =~ /CaptureResult\$Key/ ? 'result' : '?';
  $kind{$c} = $k;
}
for my $c (sort keys %file) {
  my $p = $file{$c}; open my $f, '<', $p or next; my @l = <$f>; close $f;
  my (%cls, %newi, %idx);
  for my $x (@l) {
    if ($x =~ /^\s*\.method/) { %cls = (); %newi = (); %idx = (); next }
    if ($x =~ /const-class (\w+), (\S+)/) { $cls{$1} = $2; next }
    # A primitive key type (Integer.TYPE...) has the vendor type of its boxed class.
    if ($x =~ m{sget-object (\w+), (Ljava/lang/(?:Integer|Byte|Long|Float|Double|Boolean);)->TYPE:}) { $cls{$1} = $2; next }
    if ($x =~ /new-instance (\w+), (L[^;]+;)/) { $newi{$1} = $2; next }
    if ($x =~ /const(?:\/4|\/16)? (\w+), (-?0x[0-9a-f]+|-?\d+)$/) { my ($r,$v)=($1,$2); $v = $v =~ /0x/ ? ($v =~ /^-/ ? -hex(substr($v,1)) : hex($v)) : $v; $idx{$r} = $v; next }
    if ($x =~ /invoke-direct \{(\w+), (\w+)\}, (L[^;]+;)-><init>\(I\)V/) { $newi{$1} = "$3#" . ($idx{$2} // '?'); next }
    if ($x =~ /invoke-static \{(\w+), (\w+)\}, (L[^;]+;)->a\(Ljava\/util\/function\/Supplier;Ljava\/lang\/Class;\)/) {
      my ($sv, $cv, $h) = ($1, $2, $3);
      my ($sc, $i) = split /#/, ($newi{$sv} // '?#?');
      my $sm = supplier($sc); my $n = $sm->{$i} // $sm->{default} // "?($sc#$i)";
      my $t = $cls{$cv} // '?'; $t =~ s/^L//; $t =~ s/;$//; $t =~ s{/}{.}g;
      print join("\t", $kind{$h} // '?', $n, $t), "\n";
    }
  }
}
