#!/usr/bin/env perl
# strrefs.pl LLVM_BIN_DIR LIB [DEMANGLED_REGEX]
#
# REGEX may also be an address range "0xSTART-0xEND" (e.g. a function reached through a veneer).
#
# For every defined dynamic function of an ARM64 ELF whose demangled name matches the regex
# (default: all), print the C strings it builds with adrp+add (or adrp+ldr of a pointer is not
# followed) and the PLT calls it makes, in order. Used to see which metadata tag names, JSON
# keys and properties a function of the MIVI framework reads.
#
# Output: "### <function>" then one line per reference: "  str <text>" or "  call <symbol>".
use strict;
use warnings;

my ($bin, $lib, $re) = @ARGV;
die "usage: $0 LLVM_BIN_DIR LIB [REGEX]\n" unless $bin && $lib && -f $lib;
$re //= '.';

# LOAD segments for vaddr -> file offset.
my @segs;
for (`$bin/llvm-readelf -lW '$lib'`) {
    next unless /^\s+LOAD\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+0x[0-9a-f]+\s+0x([0-9a-f]+)/;
    push @segs, [hex($2), hex($1), hex($3)];
}
open my $fh, '<:raw', $lib or die "$lib: $!";
sub cstr {
    my ($va) = @_;
    for my $s (@segs) {
        my ($v, $o, $sz) = @$s;
        next unless $va >= $v && $va < $v + $sz;
        seek $fh, $o + ($va - $v), 0;
        read $fh, my $buf, 256;
        my ($str) = $buf =~ /^([\x20-\x7e]{3,})\0/;
        return $str;
    }
    return undef;
}

# Functions: address, size, demangled name.
my @fns;
my @syms = `$bin/llvm-nm -D --defined-only -S '$lib'`;
open my $dm, '-|', "$bin/llvm-nm -D --defined-only -S '$lib' | $bin/llvm-cxxfilt" or die;
my @dem = <$dm>;
close $dm;
if ($re =~ /^0x([0-9a-f]+)-0x([0-9a-f]+)$/) {
    push @fns, [hex($1), hex($2) - hex($1), "range $re"];
    $re = "^\$NOMATCH";
}
for my $i (0 .. $#syms) {
    my @f = split ' ', $syms[$i];
    next unless @f >= 4 && $f[2] =~ /^[TtWw]$/;
    my ($name) = $dem[$i] =~ /^\S+\s+\S+\s+\S+\s+(.*)$/;
    next unless defined $name && $name =~ /$re/;
    push @fns, [hex($f[0]), hex($f[1]), $name];
}

for my $fn (sort { $a->[0] <=> $b->[0] } @fns) {
    my ($a, $sz, $name) = @$fn;
    next unless $sz;
    $name =~ s/std::__1:://g;
    $name =~ s/basic_string<char, char_traits<char>, allocator<char> >/string/g;
    print "### $name\n";
    my %page;
    my $cmd = sprintf("%s/llvm-objdump -d --no-show-raw-insn --start-address=0x%x --stop-address=0x%x '%s' | %s/llvm-cxxfilt",
        $bin, $a, $a + $sz, $lib, $bin);
    for (`$cmd`) {
        if (/\badrp\s+(x\d+),\s+0x([0-9a-f]+)/) { $page{$1} = hex($2); next; }
        if (/\badd\s+(x\d+),\s+(x\d+),\s+#(\d+|0x[0-9a-f]+)/ && exists $page{$2}) {
            my $off = $3 =~ /^0x/ ? hex($3) : $3;
            my $s = cstr($page{$2} + $off);
            print "  str $s\n" if defined $s;
            $page{$1} = $page{$2} + $off if $1 ne $2;
            next;
        }
        if (/\bbl\s+0x[0-9a-f]+\s+<(.+?)(?:\@plt)?>\s*$/) {
            my $c = $1;
            next if $c =~ /\+0x|Log::|log_print|__cfi|shared_weak|operator (new|delete)|basic_string|memcpy|memset|strlen|mutex|__tree|__hash/;
            $c =~ s/std::__1:://g;
            $c =~ s/basic_string<char, char_traits<char>, allocator<char> >/string/g;
            print "  call $c\n";
        }
    }
}
