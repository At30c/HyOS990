#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: packing of the S20+ boot images without Python.
#   dt-table  : Android device tree table (magic 0xd7b7ab1e), used in the
#               boot.img dtb and in the Samsung dtbo.img.
#   boot-repack: replaces kernel and dtb of a header v2 boot.img, keeping
#               ramdisk, second, recovery_dtbo, cmdline and addresses.
#   boot-info : shows the header fields of a boot.img.
# Formats: AOSP system/libufdt (dt_table.h) and system/tools/mkbootimg (bootimg.h).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }

help() {
    cat <<'EOF'
Usage: scripts/bootimg.sh dt-table OUTPUT INPUT...
       scripts/bootimg.sh boot-repack ORIGINAL OUTPUT [--kernel FILE] [--dtb FILE] [--ramdisk FILE] [--fatal-reboot-target bootloader|recovery] [--ab]
       scripts/bootimg.sh boot-unpack ORIGINAL DIRECTORY
       scripts/bootimg.sh boot-info FILE

dt-table: each INPUT is FILE.dtb[o]:ID:REV:CUSTOM0:CUSTOM1 (decimal numbers
or 0x...). Samsung uses CUSTOM0/CUSTOM1 as a board revision range
(dtb-hw_rev/dtb-hw_rev_end or dtbo-hw_rev/dtbo-hw_rev_end), with ID and REV zeroed.
Big-endian table, page_size 2048, version 0, contiguous blobs, like the factory one.

boot-repack: header v2 only (S20+). The id (SHA-1) is recomputed as in
mkbootimg. No AVB signature is added: the resulting boot.img requires an
unlocked bootloader and a vbmeta with verification disabled.
EOF
}

# --- binary utilities (no Python) ------------------------------------------------
u32le() { od -An -tu4 --endian=little -j "$2" -N4 -- "$1" | tr -d ' '; }
u64le() { od -An -tu8 --endian=little -j "$2" -N8 -- "$1" | tr -d ' '; }
put_u32le() { local v=$1; printf "\\x$(printf %02x $((v & 255)))\\x$(printf %02x $(((v >> 8) & 255)))\\x$(printf %02x $(((v >> 16) & 255)))\\x$(printf %02x $(((v >> 24) & 255)))"; }
put_u32be() { local v=$1; printf "\\x$(printf %02x $(((v >> 24) & 255)))\\x$(printf %02x $(((v >> 16) & 255)))\\x$(printf %02x $(((v >> 8) & 255)))\\x$(printf %02x $((v & 255)))"; }
# Same conversion, but as escape text (\xNN) for printf; needed when the value
# goes through command substitution, which drops null bytes.
esc_u32le() { local v=$1; printf '\\x%02x\\x%02x\\x%02x\\x%02x' $((v & 255)) $(((v >> 8) & 255)) $(((v >> 16) & 255)) $(((v >> 24) & 255)); }
pad_to() { # pad_to FILE ALIGNMENT: pads with zeros up to the multiple
    local size rest
    size=$(stat -c %s -- "$1"); rest=$(( (size + $2 - 1) / $2 * $2 - size ))
    (( rest == 0 )) || head -c "$rest" /dev/zero >> "$1"
}
num() { [[ $1 =~ ^(0x[0-9a-fA-F]+|[0-9]+)$ ]] || fail "Invalid number: $1"; printf '%d' "$1"; }

dt_table() {
    local out=$1 tmp entry file id rev c0 c1 count offset size header=32 esize=32
    shift
    (( $# > 0 )) || fail 'dt-table without inputs.'
    count=$#
    tmp=$(mktemp -d)
    : > "$tmp/entries"; : > "$tmp/blobs"
    offset=$(( header + count * esize ))
    for entry in "$@"; do
        IFS=: read -r file id rev c0 c1 <<< "$entry"
        [[ -f $file && -n $c1 ]] || fail "Invalid input: $entry"
        [[ $(od -An -tx1 -N4 -- "$file" | tr -d ' ') == d00dfeed ]] || fail "Not a device tree blob: $file"
        size=$(stat -c %s -- "$file")
        { put_u32be "$size"; put_u32be "$offset"; put_u32be "$(num "$id")"; put_u32be "$(num "$rev")"
          put_u32be "$(num "$c0")"; put_u32be "$(num "$c1")"; put_u32be 0; put_u32be 0; } >> "$tmp/entries"
        cat -- "$file" >> "$tmp/blobs"
        offset=$(( offset + size ))
    done
    { put_u32be $((0xd7b7ab1e)); put_u32be "$offset"; put_u32be "$header"; put_u32be "$esize"
      put_u32be "$count"; put_u32be "$header"; put_u32be 2048; put_u32be 0
      cat "$tmp/entries" "$tmp/blobs"; } > "$out.tmp"
    rm -rf -- "$tmp"
    mv -- "$out.tmp" "$out"
}

# Header v0-v2 fields (bootimg.h): offsets in bytes.
boot_fields() {
    local f=$1
    [[ $(head -c 8 -- "$f") == 'ANDROID!' ]] || fail "Not a boot.img: $f"
    B_KSIZE=$(u32le "$f" 8)   B_KADDR=$(u32le "$f" 12)
    B_RSIZE=$(u32le "$f" 16)  B_SSIZE=$(u32le "$f" 24)
    B_PAGE=$(u32le "$f" 36)   B_VER=$(u32le "$f" 40)
    B_RDSIZE=$(u32le "$f" 1632) B_HSIZE=$(u32le "$f" 1644) B_DSIZE=$(u32le "$f" 1648)
    B_DADDR=$(u64le "$f" 1652)
}

boot_info() {
    boot_fields "$1"
    printf 'header_version=%s page_size=%s header_size=%s\n' "$B_VER" "$B_PAGE" "$B_HSIZE"
    printf 'kernel=%s ramdisk=%s second=%s recovery_dtbo=%s dtb=%s\n' "$B_KSIZE" "$B_RSIZE" "$B_SSIZE" "$B_RDSIZE" "$B_DSIZE"
    printf 'cmdline=%s\n' "$(dd if="$1" bs=1 skip=64 count=512 status=none | tr -d '\0')"
}

boot_repack() {
    local orig=$1 out=$2 kernel='' dtb='' ramdisk='' fatal_target='' ab=false tmp off pages
    shift 2
    while (( $# )); do
        case $1 in
            --kernel) kernel=${2:?}; shift 2 ;;
            --dtb) dtb=${2:?}; shift 2 ;;
            --ramdisk) ramdisk=${2:?}; shift 2 ;;
            --fatal-reboot-target) fatal_target=${2:?}; [[ $fatal_target == bootloader || $fatal_target == recovery ]] || fail "Invalid fatal target: $fatal_target"; shift 2 ;;
            # Virtual A/B: hyos.ab=1 makes the kernel (ExtremeKRNL patch 0017) pick the slot from misc.
            --ab) ab=true; shift ;;
            *) fail "Unknown option: $1" ;;
        esac
    done
    [[ -n $kernel || -n $dtb || -n $ramdisk || -n $fatal_target || $ab == true ]] || fail 'Provide --kernel, --dtb or --ramdisk.'
    boot_fields "$orig"
    (( B_VER == 2 )) || fail "Header v$B_VER not supported (v2 only)."
    tmp=$(mktemp -d)
    # Extracts the sections of the original, in v2 format order.
    off=$B_PAGE
    extract() { # extract NAME SIZE
        if (( $2 > 0 )); then
            dd if="$orig" of="$tmp/$1" bs=1M iflag=skip_bytes,count_bytes skip="$off" count="$2" status=none
        else
            : > "$tmp/$1"
        fi
        off=$(( off + ($2 + B_PAGE - 1) / B_PAGE * B_PAGE ))
    }
    extract kernel "$B_KSIZE"; extract ramdisk "$B_RSIZE"; extract second "$B_SSIZE"
    extract recovery_dtbo "$B_RDSIZE"; extract dtb "$B_DSIZE"
    [[ -z $kernel ]] || cp -- "$kernel" "$tmp/kernel"
    [[ -z $dtb ]] || cp -- "$dtb" "$tmp/dtb"
    [[ -z $ramdisk ]] || cp -- "$ramdisk" "$tmp/ramdisk"
    local ks ds rs ss rds
    ks=$(stat -c %s "$tmp/kernel") rs=$(stat -c %s "$tmp/ramdisk") ss=$(stat -c %s "$tmp/second")
    rds=$(stat -c %s "$tmp/recovery_dtbo") ds=$(stat -c %s "$tmp/dtb")
    # id: SHA-1 of each section followed by its size (u32 LE), as in mkbootimg v2.
    local sha
    sha=$( { cat "$tmp/kernel"; put_u32le "$ks"; cat "$tmp/ramdisk"; put_u32le "$rs"
             cat "$tmp/second"; put_u32le "$ss"; cat "$tmp/recovery_dtbo"; put_u32le "$rds"
             cat "$tmp/dtb"; put_u32le "$ds"; } | sha1sum | cut -c1-40 )
    # Header: copy of the original with updated sizes and id.
    head -c "$B_PAGE" -- "$orig" > "$tmp/header"
    patch_at() { printf "$2" | dd of="$tmp/header" bs=1 seek="$1" conv=notrunc status=none; }
    patch_at 8 "$(esc_u32le "$ks")"
    patch_at 16 "$(esc_u32le "$rs")"
    patch_at 1648 "$(esc_u32le "$ds")"
    local idbin='' i
    for (( i = 0; i < 40; i += 2 )); do idbin+="\\x${sha:i:2}"; done
    for (( i = 0; i < 12; i++ )); do idbin+='\x00'; done
    patch_at 576 "$idbin"
    if [[ -n $fatal_target || $ab == true ]]; then
        local cmdline token
        local -a tokens=() kept=()
        cmdline=$( { dd if="$orig" bs=1 skip=64 count=512 status=none; dd if="$orig" bs=1 skip=608 count=1024 status=none; } | tr -d '\0')
        read -r -a tokens <<< "$cmdline"
        for token in "${tokens[@]}"; do
            case $token in
                androidboot.init_fatal_reboot_target=*|androidboot.init_fatal_panic=*)
                    [[ -z $fatal_target ]] && kept+=("$token") ;;
                hyos.ab=*) ;;
                *) kept+=("$token") ;;
            esac
        done
        [[ -z $fatal_target ]] || kept+=("androidboot.init_fatal_reboot_target=$fatal_target" "androidboot.init_fatal_panic=false")
        ! $ab || kept+=(hyos.ab=1)
        cmdline="${kept[*]}"
        (( ${#cmdline} < 1536 )) || fail 'Boot command line exceeds 1535 bytes.'
        printf '%s' "$cmdline" > "$tmp/cmdline"
        dd if=/dev/zero of="$tmp/header" bs=1 seek=64 count=512 conv=notrunc status=none
        dd if=/dev/zero of="$tmp/header" bs=1 seek=608 count=1024 conv=notrunc status=none
        head -c 512 "$tmp/cmdline" | dd of="$tmp/header" bs=1 seek=64 conv=notrunc status=none
        tail -c +513 "$tmp/cmdline" | dd of="$tmp/header" bs=1 seek=608 conv=notrunc status=none
    fi
    : > "$out.tmp"
    for part in header kernel ramdisk second recovery_dtbo dtb; do
        cat "$tmp/$part" >> "$out.tmp"
        pad_to "$out.tmp" "$B_PAGE"
    done
    # Samsung marker after the sections (the bootloader warns "not SEANDROID enforcing"
    # without it). The Samsung SignerVer signature is not reproducible and is left out.
    printf SEANDROIDENFORCE >> "$out.tmp"
    rm -rf -- "$tmp"
    mv -- "$out.tmp" "$out"
}

boot_unpack() { # boot_unpack ORIGINAL DIRECTORY: kernel, ramdisk, second, recovery_dtbo and dtb
    local orig=$1 dir=$2 off name size
    boot_fields "$orig"
    (( B_VER == 2 )) || fail "Header v$B_VER not supported (v2 only)."
    mkdir -p -- "$dir"
    off=$B_PAGE
    for name in kernel:$B_KSIZE ramdisk:$B_RSIZE second:$B_SSIZE recovery_dtbo:$B_RDSIZE dtb:$B_DSIZE; do
        size=${name#*:} name=${name%%:*}
        if (( size > 0 )); then
            dd if="$orig" of="$dir/$name" bs=1M iflag=skip_bytes,count_bytes skip="$off" count="$size" status=none
        else
            : > "$dir/$name"
        fi
        off=$(( off + (size + B_PAGE - 1) / B_PAGE * B_PAGE ))
    done
}

[[ $# -gt 0 ]] || { help; exit 0; }
case $1 in
    -h|--help) help ;;
    dt-table) shift; (( $# >= 2 )) || fail 'Usage: dt-table OUTPUT INPUT...'; dt_table "$@" ;;
    boot-repack) shift; (( $# >= 2 )) || fail 'Usage: boot-repack ORIGINAL OUTPUT [--kernel FILE] [--dtb FILE] [--ramdisk FILE]'; boot_repack "$@" ;;
    boot-unpack) shift; (( $# == 2 )) || fail 'Usage: boot-unpack ORIGINAL DIRECTORY'; boot_unpack "$@" ;;
    boot-info) shift; boot_info "${1:?}" ;;
    *) fail "Unknown command: $1" ;;
esac
