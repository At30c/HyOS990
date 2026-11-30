#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Audits the library graph of the Android.bp files without running Soong or Python.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
mode=audit
query=''
if [[ ${1:-} == --sources ]]; then
    [[ $# -ge 2 && $# -le 3 ]] || exit 2
    mode=sources; query=$2; shift 2
fi
[[ $# -le 1 ]] || { printf 'Usage: bash scripts/audio_dependencies.sh [--sources MODULE] [base]\n' >&2; exit 2; }
base=${1:-"$HYOS_TOOLS_DIR/audio-lineage/base-lineage-20.0"}
hyos_check_dependencies audio-audit check
perl - "$mode" "$base" "$query" "${HYOS_AUDIO_BUILD_TARGETS[@]}" <<'PERL'
use strict;
use warnings;
use File::Find;
use Text::Balanced qw(extract_bracketed);
use File::Basename qw(dirname);
use File::Glob qw(bsd_glob);
$| = 1; # Keeps the full records before the summary sent to stderr.
my ($mode, $base, $query, @queue) = @ARGV;
die "Error: source base missing: $base\n" unless -d $base;
my (%modules, %seen, %missing);
find({ no_chdir => 1, wanted => sub {
    if (-d $_ && $_ =~ m{/(?:\.git|tests?|benchmark|benchmarks|fuzzer|fuzzers)$}) {
        $File::Find::prune = 1; return;
    }
    return unless -f $_ && m{\.bp$};
    open my $fh, '<', $_ or die "Error reading $_: $!\n";
    local $/; my $text = <$fh>;
    $text =~ s{("(?:\\.|[^"\\])*")|//[^\n]*|/\*.*?\*/}{defined($1) ? $1 : ''}gse;
    while ($text =~ /^\w+\s*(?=\{)/mg) {
        my $start = pos($text);
        my ($body) = extract_bracketed(substr($text, $start), '{}');
        next unless defined $body && length $body;
        pos($text) = $start + length($body);
        my ($name) = $body =~ /\bname\s*:\s*"([^"]+)"/;
        next unless defined $name;
        my %deps;
        while ($body =~ /\b(?:defaults|shared_libs|static_libs|whole_static_libs|header_libs|export_header_lib_headers|export_shared_lib_headers|export_static_lib_headers|generated_headers|generated_sources|interfaces|imports)\s*:\s*\[([^\]]*)\]/g) {
            my $values = $1;
            $deps{$1} = 1 while $values =~ /"([^":]+)"/g;
        }
        my @sources;
        while ($body =~ /\bsrcs\s*:\s*\[([^\]]*)\]/g) {
            my $values = $1;
            push @sources, ($values =~ /"([^"]+)"/g);
            $deps{$1} = 1 while $values =~ /":([^"{}]+)(?:\{[^"}]*\})?"/g;
        }
        (my $path = $_) =~ s{^\Q$base\E/}{};
        $modules{$name} = { path => $path, deps => [sort keys %deps], srcs => \@sources };
    }
}}, $base);
if ($mode eq 'sources') {
    my %visited;
    my $emit;
    $emit = sub {
        my ($name) = @_;
        return if $visited{$name}++;
        die "Error: source module missing: $name\n" unless exists $modules{$name};
        my $dir = dirname("$base/$modules{$name}{path}");
        for my $src (@{$modules{$name}{srcs}}) {
            if ($src =~ /^:([^{}]+)(?:\{[^}]*\})?$/) { $emit->($1); next; }
            my @files = grep { -f $_ } bsd_glob("$dir/$src");
            die "Error: source missing: $dir/$src\n" unless @files;
            print "$_\0" for @files;
        }
    };
    $emit->($query);
    exit 0;
}
while (@queue) {
    my $name = shift @queue;
    next if $seen{$name}++;
    my $resolved = $name;
    if (!exists $modules{$resolved}) {
        # C++/NDK libraries generated from aidl_interface.
        $resolved =~ s/(?:-V\d+)?-(?:cpp|ndk|ndk_platform)$//;
        $resolved =~ s/-V\d+$//;
        $resolved =~ s/_genc\+\+(?:_headers)?$//;
    }
    if (exists $modules{$resolved}) {
        print "[SOURCE]\t$name\t$modules{$resolved}{path}\n";
        push @queue, @{$modules{$resolved}{deps}};
    } else {
        $missing{$name} = 1;
    }
}
print "[MISSING]\t$_\n" for sort keys %missing;
printf STDERR "Modules checked: %d; without an available definition: %d.\n", scalar(keys %seen), scalar(keys %missing);
print STDERR "Conservative audit of the declarations, including conditional variants; does not replace building/linking.\n";
exit(keys(%missing) ? 1 : 0);
PERL
