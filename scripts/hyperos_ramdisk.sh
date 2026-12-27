#!/usr/bin/env bash
# HyOS990: prints a directory with the HyperOS generic first-stage ramdisk pieces needed by
# compressed virtual A/B (Android 17 first-stage init, snapuserd and toolbox_ramdisk with its
# links, snapuserd.rc), taken from init_boot.img of the downloaded HyperOS fastboot package.
# By At30c, GPL-3.0-or-later. The extraction is cached in <extraction>/stock/.
#
# Usage: bash scripts/hyperos_ramdisk.sh [--extract DIR]
#   DIR: HyperOS extraction (default: the only one of the configs/hyperos.conf donor, out/extract/hyperos/<DEVICE>/<version>).
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
extract=''
while (( $# )); do
    case $1 in
        --extract) extract=${2:?}; shift 2 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
fail() { echo "Error: $*" >&2; exit 1; }
if [[ -z $extract ]]; then
    # Only the donor of configs/hyperos.conf: other HyperOS extractions (rodin, the MediaTek ROM the
    # MIVI camera stack takes its libraries from, since 0.2.9) are not the base.
    donor=$(sed -n 's/^DEVICE=//p' "$root/configs/hyperos.conf" | tail -n1)
    [[ -n $donor ]] || fail "no DEVICE in configs/hyperos.conf; pass --extract."
    mapfile -t candidates < <(find "$HYOS_OUT_DIR/extract/hyperos/$donor" -mindepth 2 -maxdepth 2 -name fs -type d \
        -printf '%h\n' 2>/dev/null | LC_ALL=C sort)
    (( ${#candidates[@]} == 1 )) || fail "expected one HyperOS extraction, found ${#candidates[@]}; pass --extract."
    extract=${candidates[0]}
fi
version=${extract##*/} codename=${extract%/*}; codename=${codename##*/}
stock="$extract/stock"
out="$stock/init_boot-ramdisk"
exec 9> "$extract/.hyperos-ramdisk.lock"
flock 9
# Layout 2: the directory skeleton of the generic ramdisk is kept too. Layout 1 lacked the empty
# directories and the first-stage init aborted (mount of /second_stage_resources, ENOENT).
LAYOUT=3
if [[ ! -f $out/.ready || $(cat -- "$out/.layout" 2>/dev/null) != "$LAYOUT" ]]; then
    tmp=$(mktemp -d "$extract/.init_boot.XXXXXX")
    trap 'rm -rf -- "$tmp"' EXIT
    image="$stock/init_boot.img"
    origin=$(cat -- "$out/.ready" 2>/dev/null || true)
    if [[ ! -f $image ]]; then
        mapfile -t packages < <(find "$HYOS_OUT_DIR/downloads/hyperos/$codename" -maxdepth 1 -name "*${version}*.tgz" -type f)
        (( ${#packages[@]} == 1 )) || fail "HyperOS package of $codename $version not found in out/downloads."
        echo "Extracting init_boot.img from ${packages[0]##*/}..." >&2
        tar -xzf "${packages[0]}" -C "$tmp" --wildcards '*/images/init_boot.img'
        found=$(find "$tmp" -name init_boot.img -type f | head -n 1)
        [[ -n $found ]] || fail 'init_boot.img missing from the HyperOS package.'
        mkdir -p "$stock"
        install -m 0644 -- "$found" "$image"
        origin=${packages[0]##*/}
    fi
    [[ $(head -c 8 "$image") == 'ANDROID!' ]] || fail 'init_boot.img invalid.'
    # Boot image header v3/v4: kernel_size at 8, ramdisk_size at 12, header_version at 40; the
    # ramdisk starts at the 4096-byte page after the header.
    [[ $(od -An -tu4 -j40 -N4 "$image" | tr -d ' ') =~ ^[34]$ ]] || fail 'init_boot.img header is not v3/v4.'
    size=$(od -An -tu4 -j12 -N4 "$image" | tr -d ' ')
    dd if="$image" of="$tmp/ramdisk" bs=4096 skip=1 iflag=count_bytes count="$size" status=none
    mkdir -p "$tmp/rd"
    (cd "$tmp/rd" && lz4 -dc ../ramdisk | cpio -idm --quiet --no-absolute-filenames)
    for f in init system/bin/snapuserd_ramdisk system/bin/toolbox_ramdisk system/etc/init/snapuserd.rc; do
        [[ -f $tmp/rd/$f ]] || fail "$f missing from the HyperOS ramdisk."
    done
    [[ -d $tmp/rd/second_stage_resources ]] || fail 'second_stage_resources missing from the HyperOS ramdisk.'
    grep -aq 'snapuserd' "$tmp/rd/init" || fail 'the HyperOS first-stage init does not know snapuserd.'
    # Layout 3: the Xiaomi first-stage init always injects two mi_product entries (ext4 and erofs)
    # with avb=vbmeta. With a slot suffix, any avb entry makes the first stage wait for the
    # physical vbmeta partitions of the device tree with _a (boot_a, dtbo_a, harx_a...), which the
    # S20+ does not have, and it panics after 10 s. The injected flags are the constant 0x4d401
    # (wait, slotselect, nofail, avb, logical, first_stage_mount; FsMgrFlags of AOSP 15) built by
    # "mov w19, #0xd401; movk w19, #4, lsl #16" at file offset 0x1530a8 (0x3530a8) of this exact
    # binary; the immediate becomes 0x9401, which only drops avb (bit 14). HyOS990 change (At30c).
    # Checked builds: nezha OS4.0.5.0, mist OS4.0.7.0 and amethyst OS4.0.1.0 (the same init as mist; mov at 0x1530a8, its movk
    # 16 bytes later), and rodin OS4.0.5.0 (the
    # MediaTek init, 27/12/2026: the same instruction at 0x16b178, building the /mnt/vendor/mi_product ext4 entry with
    # "ro,barrier=1,discard" and avb=vbmeta, then orr into its flags).
    case $(sha256sum < "$tmp/rd/init" | cut -c1-64) in
        # at: the mov; movk: its movk w19, #4, lsl #16 (16 bytes later in the mist/amethyst init, the next instruction in
        # rodin; not checked for nezha, whose binary was only checked for the mov).
        909fde50583983d7298133d1d2259406fe2061ffc61b9f308df74be708fbe4fc) at=$((0x1530a8)) movk= ;;
        e9cf9a7e7cd920107f264a24fb27716f1bc8ac2b1ce02defd6eb37e3c0960629) at=$((0x1530a8)) movk=$((0x1530b8)) ;;
        019f3cd918366f59cbba10ec929cdeb144334d1e1c1300fbf18a5c8026eff26c) at=$((0x16b178)) movk=$((0x16b17c)) ;;
        *) fail 'unknown HyperOS first-stage init; the mi_product avb patch was made for another binary.' ;;
    esac
    [[ $(od -An -tx1 -j "$at" -N4 "$tmp/rd/init" | tr -d ' ') == 33809a52 &&
       ( -z $movk || $(od -An -tx1 -j "$movk" -N4 "$tmp/rd/init" | tr -d ' ') == 9300a072 ) ]] ||
        fail 'unexpected instruction at the mi_product flags of the HyperOS init.'
    printf '\x33\x80\x92\x52' | dd of="$tmp/rd/init" bs=1 seek="$at" conv=notrunc status=none
    # Everything but the ramdisk build.prop (Xiaomi bootimage identity).
    rm -f -- "$tmp/rd/system/etc/ramdisk/build.prop"
    rm -rf -- "$out"; mkdir -p "$out"
    cp -a -- "$tmp/rd/." "$out/"
    (cd "$out" && find . -type f ! -name .ready ! -name .layout -print0 | LC_ALL=C sort -z | xargs -0 sha256sum > ../init_boot-ramdisk.sha256)
    printf '%s\n' "${origin:-init_boot.img}" > "$out/.ready"
    printf '%s\n' "$LAYOUT" > "$out/.layout"
fi
(cd "$out" && sha256sum --status -c ../init_boot-ramdisk.sha256) || fail "$out diverges from its SHA-256 list."
printf '%s\n' "$out"
