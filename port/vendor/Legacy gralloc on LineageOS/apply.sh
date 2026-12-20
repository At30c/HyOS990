#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# LineageOS vendor base (27/11/2026, out/logs/lineage-boot-20261127T0110): the vendor only has the
# HIDL graphics allocator 2.0 and the passthrough mapper 2.1 (gralloc.universal990). The HyperOS
# libui (Android 17) still contains Gralloc2Mapper/Gralloc3Mapper, but GraphicBufferMapper and
# GraphicBufferAllocator skip them when android_get_device_api_level() > 35, so SurfaceFlinger
# aborts with "gralloc-mapper is missing". This module turns that conditional branch into a NOP:
#   arm64: bl <api_level>; cmp w0, #35; b.gt  ->  the b.gt becomes nop (3 sites in lib64)
#   thumb: blx <api_level>; cmp r0, #35; bgt  ->  the bgt becomes nop (2 sites in lib)
# A count different from the expected one fails (other libui build); patched files are kept.
# It also lets the allocator open /dev/ion (ion_device, versioned 202604 as in the LineageOS
# vendor policy): the platform policy only allows the dmabuf heaps, which this kernel lacks.
set -Eeuo pipefail
fs=$HYOS_PORT_DIR
patch_libui() { # patch_libui FILE ARCH EXPECTED
    perl -e '
        use strict; use warnings;
        my ($file, $arch, $expected) = @ARGV;
        open my $fh, "+<:raw", $file or die "$file: $!\n";
        local $/; my $d = <$fh>;
        my ($n, $done) = (0, 0);
        if ($arch eq "arm64") {
            for (my $i = 4; $i + 8 <= length $d; $i += 4) {
                next unless substr($d, $i, 4) eq "\x1f\x8c\x00\x71";              # cmp w0, #35
                my $bl = unpack("V", substr($d, $i - 4, 4));
                next unless ($bl & 0xfc000000) == 0x94000000;                     # bl
                my $next = unpack("V", substr($d, $i + 4, 4));
                if (($next & 0xff00001f) == 0x5400000c) {                         # b.gt
                    substr($d, $i + 4, 4) = "\x1f\x20\x03\xd5"; $n++;             # nop
                } elsif ($next == 0xd503201f) { $done++ }
            }
        } else {
            for (my $i = 4; $i + 4 <= length $d; $i += 2) {
                next unless substr($d, $i, 2) eq "\x23\x28";                       # cmps r0, #35
                my $hi = unpack("v", substr($d, $i - 4, 2)); my $lo = unpack("v", substr($d, $i - 2, 2));
                next unless ($hi & 0xf800) == 0xf000 && ($lo & 0xc000) == 0xc000;   # bl/blx
                my $next = substr($d, $i + 2, 2);
                if (substr($next, 1, 1) eq "\xdc") { substr($d, $i + 2, 2) = "\x00\xbf"; $n++ }  # bgt -> nop
                elsif ($next eq "\x00\xbf") { $done++ }
            }
        }
        if ($n == 0 && $done == $expected) { print "$file: already patched\n"; exit 0 }
        die "$file: $n site(s) found, expected $expected; libui not recognized\n" unless $n == $expected && $done == 0;
        seek $fh, 0, 0; print {$fh} $d; close $fh or die $!;
        print "$file: $n site(s) patched\n";
    ' "$1" "$2" "$3"
}
patch_libui "$fs/system/system/lib64/libui.so" arm64 3
[[ ! -f $fs/system/system/lib/libui.so ]] || patch_libui "$fs/system/system/lib/libui.so" thumb 2

cil=$fs/vendor/etc/selinux/vendor_sepolicy.cil
rule='(allow hal_graphics_allocator_default ion_device_202604 (chr_file (ioctl read write getattr lock append map open watch watch_reads)))'
grep -q 'ion_device_202604 ' "$cil" || { echo "Error: $cil has no versioned ion_device type." >&2; exit 1; }
grep -qxF "$rule" "$cil" || printf '%s\n' "$rule" >> "$cil"

# /dev/ion has no file context in the HyperOS platform (Android 17 dropped ION) nor in the
# LineageOS vendor, so ueventd leaves it as "device" and every gralloc user is denied
# (27/11/2026: allocator, surfaceflinger, bootanim, mediacodec; SurfaceFlinger then aborts with
# "output buffer not gpu writeable"). Label it ion_device and restore the AOSP (<= 14) domain rule
# "allow domain ion_device:chr_file r_file_perms"; the Exynos kernel has ION only, no dma heaps.
contexts=$fs/vendor/etc/selinux/vendor_file_contexts
grep -qE '^/dev/ion[[:space:]]' "$contexts" || printf '/dev/ion\t\tu:object_r:ion_device:s0\n' >> "$contexts"
rule='(allow domain ion_device_202604 (chr_file (ioctl read getattr lock map open watch watch_reads)))'
grep -qxF "$rule" "$cil" || printf '%s\n' "$rule" >> "$cil"
