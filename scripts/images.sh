#!/usr/bin/env bash
# HyOS990: images stage. Generates the partition images from the port work_dir
# (out/port/<device>/). The default is EROFS with LZ4 and Android metadata;
# system_dlkm uses ext4 with root owner and system_dlkm_file context.
# The mkfs.erofs parameters follow scripts/build_fs_image.sh from UN1CA
# (Salvo Giangreco, GPL-3.0-or-later; version of the fork At30c/ShitStockModOrSomething):
# lz4hc level 9, 4096-byte blocks, mount point = partition ("/" for system),
# fixed date 1640995200 and UUID derived from the mount point.
# Every image gets an AVB footer signed with the project key (scripts/avb.sh), with
# hash tree and FEC from the description of the original image of the same partition,
# kept by the extractor in config/avb/<partition>.toml.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
trap 'echo "Image generation interrupted. Run the same command to continue." >&2; exit 130' INT
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/device.sh"
source "$ROOT/scripts/progress.sh"

help() {
    cat <<'EOF'
Usage: scripts/images.sh [build] [options]
       scripts/images.sh check-deps

Generates out/images/<device>/<partition>.img for each partition in scripts/port.conf.
Incremental: an image is only rebuilt when the base, the modules touching the partition
or the fs_config/file_context change (SHA-256). Every image gets an AVB footer signed
with the project key (scripts/avb.sh); changing the key rebuilds the images.
Before the images, stamps the system with ro.hyos.version (configs/version.conf) and
ro.hyos.timestamp (scripts/stamp_rom.sh). The timestamp, base of the OTAs, only changes when
some partition or the version changes; it is kept in <output>/.stamps/rom.

Options:
  --device DEVICE     a device of devices/ (default y2s)
  --port DIRECTORY    port work_dir (default: out/port/<device>)
  --base FILE         Partition sources (default: PORT_CONFIG of the platform, or scripts/port.conf)
  --output DIRECTORY  Destination (default: out/images/<device>)
  --fast              Plain LZ4 instead of lz4hc,9 (quick tests; bigger images)
  --force             Rebuild all images

Accepted EROFS features (HyOS990 kernel driver): lz4_0padding, compr_cfgs and
big_pcluster; an image with another required feature is refused.
EOF
}

action=build device=y2s port='' base_conf='' output='' fast=false force=false
if [[ $# -gt 0 && ( $1 == build || $1 == check-deps ) ]]; then action=$1; shift; fi
while [[ $# -gt 0 ]]; do
    option=$1; shift
    case $option in
        --help|-h) help; exit 0 ;;
        --fast) fast=true; continue ;;
        --force) force=true; continue ;;
        --device|--port|--base|--output) ;;
        *) fail "Unknown option: $option" ;;
    esac
    [[ $# -gt 0 && -n $1 ]] || fail "Provide a value for $option."
    case $option in
        --device) device=$1 ;;
        --port) port=$1 ;;
        --base) base_conf=$1 ;;
        --output) output=$1 ;;
    esac
    shift
done
hyos_check_dependencies images "$action"
[[ $action != check-deps ]] || exit 0
hyos_load_device "$device" || fail "Invalid device: $device"
port=${port:-"$HYOS_OUT_DIR/port/$device"}
output=${output:-"$HYOS_OUT_DIR/images/$device"}
base_conf=${base_conf:-"$ROOT/$HYOS_PLAT_PORT_CONFIG"}
state="$port/state"
[[ -f $state/applied && ! -e $state/incomplete && ! -e $state/full ]] || \
    fail "Incomplete or outdated port in $port; run the base and patches stages first."

trim() { local s=$1; s=${s#"${s%%[![:space:]]*}"}; s=${s%"${s##*[![:space:]]}"}; printf '%s' "$s"; }
declare -A BASE=()
while IFS= read -r line || [[ -n $line ]]; do
    line=$(trim "$line")
    [[ -z $line || $line == \#* ]] && continue
    BASE[$(trim "${line%%=*}")]=$(trim "${line#*=}")
done < "$base_conf"
pick() { local -a f=(); shopt -s nullglob; f=($1); shopt -u nullglob; (( ${#f[@]} == 1 )) || fail "One extraction expected in $1."; printf '%s' "${f[0]}"; }
donor=$(hyos_donor_dir) || exit 1
# HyperOS donor of the platform and the LineageOS 24.0 vendor of the device (scripts/lineage_vendor.sh, VENDOR_CODENAME
# in devices/<device>/device.conf; y2s and y2slte share it and only differ by the DTBO in packaging).
declare -A SRC=([hyperos]="$donor"
    [lineage]="$(pick "$HYOS_OUT_DIR/extract/lineage/$HYOS_DEV_VENDOR_CODENAME/$(hyos_catalog VENDOR_VERSION)")")

# AVB metadata of the original image, kept by the extractor (HyperOS A/B: <p>_a.toml;
# LineageOS: <p>.toml).
avb_model() {
    local dir="${SRC[${BASE[$1]}]}/config/avb" f
    for f in "$dir/${1}_a.toml" "$dir/$1.toml"; do [[ -f $f ]] && { printf '%s' "$f"; return; }; done
    return 1
}
# Modules that touched the partition (from the port record) and their hash.
touched_by() { # touched_by PARTITION -> "id hash" lines
    local m
    for m in "$state"/mod/*; do
        [[ -f $m/touched ]] && grep -q "^$1"$'\t' "$m/touched" && printf '%s %s %s\n' "${m##*/}" "$(cat "$m/hash")" "$(cat "$m/apps" 2>/dev/null || true)"
    done
    return 0
}
EROFS_OK='lz4_0padding compr_cfgs big_pcluster'
check_features() { # refuses required features the kernel driver does not support
    local feats f
    feats=$(dump.erofs -s "$1" 2>/dev/null | sed -n 's/^Filesystem incompatible features: *//p')
    for f in $feats; do
        [[ " $EROFS_OK " == *" $f "* ]] || fail "$(basename "$1"): required EROFS feature not supported by the kernel: $f"
    done
}

mkdir -p -- "$output/.stamps"
level='lz4hc,9'; $fast && level=lz4
# AVB signature identity (key and process version) in the stamps.
AVB_ID="avb1 $("$ROOT/scripts/avb.sh" key-id)" || fail 'AVB key unavailable (scripts/avb.sh key).'
: > "$output/images.txt.tmp"
# Donor identity: modules that read the donor (vendor/Samsung stock identification, odm/HyperOS ODM properties, the
# Virtual A-B props...) write into the LineageOS vendor and odm too, whose base does not change with the donor; without
# it the f41 vendor and odm images of the rodin build were kept for the amethyst one (27/12/2026).
donor_id="${donor#"$HYOS_OUT_DIR"/} $(sha256sum < "$donor/.stamps/extract.done" 2>/dev/null | cut -c1-64)"
# Content identity of a partition (base, modules, donor, fs_config/file_context, AVB).
calc_id() { # calc_id PARTITION -> id
    local part=$1 fstype=erofs mods model
    [[ $part != system_dlkm ]] || fstype=ext4
    mods=$(touched_by "$part")
    model=$(avb_model "$part") || fail "AVB metadata of $part missing in ${SRC[${BASE[$part]}]}/config/avb/ (redo the ${BASE[$part]} extraction)."
    { printf '%s\n' "${fstype}1" "$level" "$mods" "$AVB_ID" "donor $donor_id"; cat "$state/base/$part.id"; sha256sum -- "$port/config/fs_config-$part" "$port/config/file_context-$part" "$model"; } | sha256sum | cut -c1-64
}
# ROM stamp (ro.hyos.version and ro.hyos.timestamp, scripts/stamp_rom.sh; modeled on
# stamp_build_info.sh from ShitStockMod). The timestamp is the base of the OTAs: it only changes
# when the content of some partition or the version (configs/version.conf) changes; otherwise it is reused.
rom_state=$( { for part in $(printf '%s\n' "${!BASE[@]}" | LC_ALL=C sort); do printf '%s %s\n' "$part" "$(calc_id "$part")"; done
    cat -- "$ROOT/configs/version.conf"; } | sha256sum | cut -c1-64)
rom_stamp="$output/.stamps/rom" rom_ts=''
if [[ -f $rom_stamp && $(sed -n 's/^state=//p' "$rom_stamp") == "$rom_state" ]]; then
    rom_ts=$(sed -n 's/^timestamp=//p' "$rom_stamp")
fi
[[ $rom_ts =~ ^[0-9]+$ ]] || rom_ts=$(date +%s)
bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device "$device" --timestamp "$rom_ts" || fail 'ROM stamp failed.'
printf 'state=%s\ntimestamp=%s\n' "$rom_state" "$rom_ts" > "$rom_stamp.tmp" && mv -- "$rom_stamp.tmp" "$rom_stamp"
for part in $(printf '%s\n' "${!BASE[@]}" | LC_ALL=C sort); do
    img="$output/$part.img" stamp="$output/.stamps/$part"
    fstype=erofs
    [[ $part != system_dlkm ]] || fstype=ext4
    model=$(avb_model "$part")
    id=$(calc_id "$part")
    # The system carries the stamp: a new timestamp rebuilds the image.
    [[ $part != system ]] || id=$(printf '%s rom %s\n' "$id" "$rom_ts" | sha256sum | cut -c1-64)
    if ! $force && [[ -f $img && -f $stamp && $(< "$stamp") == "$id" ]]; then
        info "- $part: kept (no changes)"
    else
        info "- $part: generating $fstype image"
        rm -f -- "$img" "$stamp"
        mount_point=$part; [[ $part != system ]] || mount_point=/
        uuid=$(uuidgen --sha1 --namespace @url --name "hyos990-$fstype:$mount_point")
        if [[ $fstype == ext4 ]]; then
            src="$port/fs/$part"
            size=$(du -sb -- "$src" | cut -f1)
            blocks=$(( (size + 4095) / 4096 + 2048 ))
            mke2fs -q -F -t ext4 -b 4096 -U "$uuid" -L "$part" \
                -O '^orphan_file,^metadata_csum_seed' -E root_owner=0:0 \
                -d "$src" "$img" "$blocks" || fail "mke2fs failed on $part."
            # The preserved paths of this partition use the same Android context.
            (
                printf 'rmdir /lost+found\n'
                find "$src" -printf '/%P\n' | while IFS= read -r path; do
                    printf 'set_inode_field "%s" uid 0\nset_inode_field "%s" gid 0\n' "$path" "$path"
                    printf 'ea_set "%s" security.selinux u:object_r:system_dlkm_file:s0\\000\n' "$path"
                done
            ) | debugfs -w -f /dev/stdin "$img" >/dev/null || fail "ext4 metadata of $part failed."
        else
            hyos_progress "Generating $part.img" "$(du -sb -- "$port/fs/$part" | cut -f1)" write "$img" -- \
                mkfs.erofs -z "$level" -b 4096 --mount-point "$mount_point" \
                    --fs-config-file "$port/config/fs_config-$part" --file-contexts "$port/config/file_context-$part" \
                    -T 1640995200 -U "$uuid" "$img" "$port/fs/$part" >/dev/null || fail "mkfs.erofs failed on $part."
            check_features "$img"
        fi
        info "  AVB footer of $part.img (hash tree and FEC) with the project key"
        "$ROOT/scripts/avb.sh" sign "$img" "$part" "$model" || fail "AVB signing of $part failed."
        printf '%s\n' "$id" > "$stamp"
    fi
    fs=$(dump.erofs -s "$img" >/dev/null 2>&1 && echo erofs || echo ext4)
    printf '%s\t%s\t%s\n' "$part" "$fs" "$(stat -c %s -- "$img")" >> "$output/images.txt.tmp"
done
mv -- "$output/images.txt.tmp" "$output/images.txt"
# EROFS compression of these images (lz4hc,9, or lz4 with --fast): scripts/ota_payload.sh refuses an incremental
# whose base used another one, since every compressed block then differs (0.3.1, 18/12/2026).
printf '%s\n' "$level" > "$output/compression"
info "Images in $output:"
while IFS=$'\t' read -r p f s; do info "  $p ($f): $(hyos_human_bytes "$s")"; done < "$output/images.txt"
printf '%s\n' "$output"
