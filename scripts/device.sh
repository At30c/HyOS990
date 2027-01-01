#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: devices and platforms (01/12/2026). By At30c, GPL-3.0-or-later.
#
# Sourced by the build scripts. Each device has devices/<device>/device.conf and belongs to a
# platform with platforms/<platform>/platform.conf. Both are read line by line as KEY=VALUE (never
# executed, like module.conf) into HYOS_DEV_<KEY> and HYOS_PLAT_<KEY>. Port modules come in three
# layers, applied together by priority: base (port/, every device), platform
# (platforms/<platform>/port/) and device (devices/<device>/port/); a module of a later layer
# replaces the one with the same partition/name of an earlier layer. A device can inherit another
# one of the same platform (INHERITS=<device> in device.conf, for example y2slte from y2s): its keys
# are the defaults of the device's own, and its port/ layer comes before the device's own. Modules
# read hardware values (panel, fingerprint, partitions) from these keys: HYOS_DEV_<KEY> in apply.sh and
# compile.sh, ${HYOS_DEV_<KEY>} in props.txt; REQUIRES=<KEY>=<value> in module.conf turns a module on
# only for the devices that have that hardware. See docs/porting.md.
#
# One ROM for several devices (20/12/2026): SHARED_DEVICES="<device> ..." in device.conf lists other
# devices the images of this one also serve (y2slte: y2s). They may only differ in what
# the installer and the running system choose by model: names, MODEL, PRODUCT_MODEL, maintainer and the
# DTBO (KERNEL_DEVICE_FRAGMENT, KERNEL_DTBO_TABLE); any other difference is refused. The loaded
# device comes first in HYOS_DEV_SHARED_TABLE, one line per device:
#   <device>|<NAME>|<MODEL>|<PRODUCT_MODEL>|<KERNEL_DEVICE_FRAGMENT>|<KERNEL_DTBO_TABLE>
#
# Functions:
#   hyos_devices             prints the device names, one per line
#   hyos_device_valid NAME   status 0 when devices/NAME/device.conf exists
#   hyos_load_device NAME    loads both files (fails on a missing or invalid one) and sets
#                            HYOS_DEVICE_DIR, HYOS_PLATFORM_DIR and HYOS_DEVICE_LAYERS (the device
#                            directories, inherited first, separated by newlines)
#   hyos_module_dir REL      directory of module REL (partition/name) for the loaded device: the
#                            last layer that has it (device, inherited device, platform, base)
#   hyos_shared_models       ro.bootloader models the packages of the loaded device accept, one per line
#   hyos_package_name        PACKAGE_NAME of the loaded device, or its codename (package file names)
#   hyos_donor_value KEY     KEY (DEVICE, REGION, VERSION...) of the platform's HyperOS donor configuration
#   hyos_donor_dir [DIR]     the donor's extraction under DIR (default: out/extract): the pinned VERSION,
#                            or the only one of DEVICE and REGION
#   hyos_catalog KEY         value of <catalog>_<KEY> from scripts/dependencies.sh, for
#                            KERNEL_* (platform KERNEL_CATALOG) or VENDOR_* (device VENDOR_CATALOG)
#
# Firmware per platform (20/12/2026): HYPEROS_CONFIG and PORT_CONFIG in platform.conf choose the HyperOS
# donor and the source of each partition; without them the platform uses configs/hyperos.conf
# and scripts/port.conf. They end up in HYOS_PLAT_HYPEROS_CONFIG and HYOS_PLAT_PORT_CONFIG.
[[ -n ${HYOS_DEVICE_LIB:-} ]] && return 0
HYOS_DEVICE_LIB=1
# Exported: module apply.sh/compile.sh find the repository with it, at any layer depth.
export HYOS_ROOT_DIR=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)

hyos_devices() {
    local f
    for f in "$HYOS_ROOT_DIR"/devices/*/device.conf; do
        [[ -f $f ]] || continue
        f=${f%/device.conf}; printf '%s\n' "${f##*/}"
    done
}

hyos_device_valid() {
    [[ $1 =~ ^[a-z0-9_]+$ && -f $HYOS_ROOT_DIR/devices/$1/device.conf ]]
}

# _hyos_read_conf FILE PREFIX REQUIRED...: KEY=VALUE lines into global PREFIX_KEY variables.
_hyos_read_conf() {
    local file=$1 prefix=$2 line key value n=0 k; shift 2
    [[ -f $file ]] || { echo "Error: $file missing." >&2; return 1; }
    while IFS= read -r line || [[ -n $line ]]; do
        n=$((n + 1))
        line=${line#"${line%%[![:space:]]*}"}; line=${line%"${line##*[![:space:]]}"}
        [[ -z $line || $line == \#* ]] && continue
        [[ $line == *=* ]] || { echo "Error: $file:$n: line without '='." >&2; return 1; }
        key=${line%%=*} value=${line#*=}
        [[ $key =~ ^[A-Z][A-Z0-9_]*$ ]] || { echo "Error: $file:$n: invalid key '$key'." >&2; return 1; }
        value=${value#\"}; value=${value%\"}
        printf -v "${prefix}_$key" '%s' "$value"
        export "${prefix}_$key"
    done < "$file"
    for k in "$@"; do
        local v="${prefix}_$k"
        [[ -n ${!v:-} ]] || { echo "Error: $file: $k is required." >&2; return 1; }
    done
}

hyos_load_device() {
    local d=$1 conf parent pplat layers v
    hyos_device_valid "$d" || { echo "Error: unknown device '$d' (available: $(hyos_devices | tr '\n' ' '))." >&2; return 1; }
    # Start clean: keys of a device loaded before in the same shell must not leak into this one.
    for v in "${!HYOS_DEV_@}" "${!HYOS_PLAT_@}"; do unset "$v"; done
    conf="$HYOS_ROOT_DIR/devices/$d/device.conf" layers="$HYOS_ROOT_DIR/devices/$d"
    # INHERITS (one level, a device of the same platform): its keys are loaded first as defaults,
    # the device's own keys override them, and its port/ layer applies before the device's own.
    parent=$(sed -n 's/^[[:space:]]*INHERITS=[[:space:]]*//p' "$conf" | tail -1); parent=${parent%"${parent##*[![:space:]]}"}
    if [[ -n $parent ]]; then
        [[ $parent != "$d" ]] && hyos_device_valid "$parent" || { echo "Error: devices/$d/device.conf: INHERITS=$parent is not another device." >&2; return 1; }
        ! grep -q '^[[:space:]]*INHERITS=[[:space:]]*[^[:space:]]' "$HYOS_ROOT_DIR/devices/$parent/device.conf" || { echo "Error: devices/$parent inherits too; only one INHERITS level is supported." >&2; return 1; }
        _hyos_read_conf "$HYOS_ROOT_DIR/devices/$parent/device.conf" HYOS_DEV || return 1
        pplat=$HYOS_DEV_PLATFORM
        unset HYOS_DEV_SHARED_DEVICES HYOS_DEV_PACKAGE_NAME  # what a build serves is never inherited
        layers="$HYOS_ROOT_DIR/devices/$parent"$'\n'"$layers"
    fi
    _hyos_read_conf "$conf" HYOS_DEV DEVICE NAME MODEL PLATFORM VENDOR_CATALOG \
        VENDOR_CODENAME KERNEL_DEVICE_FRAGMENT KERNEL_DTBO_TABLE MAINTAINER PARTITION_SCHEME AB PARTITIONS \
        SUPER_SIZE SUPER_GROUP SUPER_GROUP_SIZE AVB_DIR AVB_VBMETA || return 1
    [[ $HYOS_DEV_DEVICE == "$d" ]] || { echo "Error: devices/$d/device.conf says DEVICE=$HYOS_DEV_DEVICE." >&2; return 1; }
    [[ $HYOS_DEV_PLATFORM =~ ^[a-z0-9_]+$ ]] || { echo "Error: invalid PLATFORM in devices/$d/device.conf." >&2; return 1; }
    [[ -z $parent || $pplat == "$HYOS_DEV_PLATFORM" ]] || { echo "Error: devices/$d/device.conf: INHERITS=$parent belongs to platform '$pplat', not $HYOS_DEV_PLATFORM." >&2; return 1; }
    _hyos_read_conf "$HYOS_ROOT_DIR/platforms/$HYOS_DEV_PLATFORM/platform.conf" HYOS_PLAT PLATFORM KERNEL_CATALOG \
        KERNEL_TREE KERNEL_DEFCONFIG KERNEL_PATCHES KERNEL_DTB_TABLE KERNEL_DTB_DIR KERNEL_DTBO_DIR \
        VENDOR_FSTAB || return 1
    [[ $HYOS_PLAT_PLATFORM == "$HYOS_DEV_PLATFORM" ]] || { echo "Error: platform.conf of $HYOS_DEV_PLATFORM says PLATFORM=$HYOS_PLAT_PLATFORM." >&2; return 1; }
    [[ $HYOS_PLAT_VENDOR_FSTAB =~ ^fstab\.[A-Za-z0-9_.-]+$ ]] || { echo "Error: platform.conf of $HYOS_DEV_PLATFORM: VENDOR_FSTAB=$HYOS_PLAT_VENDOR_FSTAB is not a fstab.<name> file name." >&2; return 1; }
    # Firmware of the platform: its own donor and partition sources, or the default ones.
    for v in HYPEROS_CONFIG PORT_CONFIG KERNEL_SCRIPT; do
        local key="HYOS_PLAT_$v"
        [[ -n ${!key:-} ]] || continue
        [[ ${!key} =~ ^[A-Za-z0-9._/-]+$ && ${!key} != /* && /${!key}/ != */../* && -f $HYOS_ROOT_DIR/${!key} ]] || {
            echo "Error: platform.conf of $HYOS_DEV_PLATFORM: $v=${!key} is not a file of the repository." >&2; return 1; }
    done
    export HYOS_PLAT_HYPEROS_CONFIG=${HYOS_PLAT_HYPEROS_CONFIG:-configs/hyperos.conf} \
        HYOS_PLAT_PORT_CONFIG=${HYOS_PLAT_PORT_CONFIG:-scripts/port.conf} \
        HYOS_PLAT_KERNEL_SCRIPT=${HYOS_PLAT_KERNEL_SCRIPT:-scripts/lineage_kernel.sh}
    # Partition layout: the builder only builds dynamic partitions with virtual A/B today; legacy
    # (system and vendor only) and single-slot devices are base changes (AGENTS.md, owner only).
    case $HYOS_DEV_PARTITION_SCHEME in
        dynamic) ;;
        legacy) echo "Error: devices/$d/device.conf: PARTITION_SCHEME=legacy (fixed system and vendor partitions) is not supported by the builder yet; ask the repository owner (AGENTS.md)." >&2; return 1 ;;
        *) echo "Error: devices/$d/device.conf: PARTITION_SCHEME must be dynamic or legacy." >&2; return 1 ;;
    esac
    case $HYOS_DEV_AB in
        virtual) ;;
        none) echo "Error: devices/$d/device.conf: AB=none (single slot) is not supported by the builder yet; ask the repository owner (AGENTS.md)." >&2; return 1 ;;
        *) echo "Error: devices/$d/device.conf: AB must be virtual or none." >&2; return 1 ;;
    esac
    [[ $HYOS_DEV_PARTITIONS =~ ^[a-z0-9_]+( [a-z0-9_]+)*$ ]] || { echo "Error: devices/$d/device.conf: PARTITIONS must be partition names separated by single spaces." >&2; return 1; }
    [[ $HYOS_DEV_SUPER_SIZE =~ ^[0-9]+$ && $HYOS_DEV_SUPER_GROUP_SIZE =~ ^[0-9]+$ ]] && (( HYOS_DEV_SUPER_GROUP_SIZE <= HYOS_DEV_SUPER_SIZE )) || { echo "Error: devices/$d/device.conf: SUPER_SIZE and SUPER_GROUP_SIZE must be byte counts, the group not above super." >&2; return 1; }
    [[ ${HYOS_DEV_BOOTLOADER_MENU:-} =~ ^(yes)?$ ]] || { echo "Error: devices/$d/device.conf: BOOTLOADER_MENU must be yes or empty." >&2; return 1; }
    [[ ${HYOS_DEV_WIRELESS_CHARGING:-} =~ ^(yes)?$ ]] || { echo "Error: devices/$d/device.conf: WIRELESS_CHARGING must be yes or empty." >&2; return 1; }
    [[ -z ${HYOS_DEV_KERNEL_DEVICE_PATCHES:-} || -d $HYOS_ROOT_DIR/$HYOS_DEV_KERNEL_DEVICE_PATCHES ]] || { echo "Error: devices/$d/device.conf: KERNEL_DEVICE_PATCHES=$HYOS_DEV_KERNEL_DEVICE_PATCHES is not a directory." >&2; return 1; }
    export HYOS_DEVICE_DIR="$HYOS_ROOT_DIR/devices/$d" HYOS_PLATFORM_DIR="$HYOS_ROOT_DIR/platforms/$HYOS_DEV_PLATFORM" \
        HYOS_DEVICE_LAYERS=$layers
    _hyos_shared_table "$d"
}

hyos_donor_value() {
    local conf="$HYOS_ROOT_DIR/${HYOS_PLAT_HYPEROS_CONFIG:?load a device first}"
    [[ -f $conf ]] || { echo "Error: HyperOS donor configuration missing: $conf" >&2; return 1; }
    sed -n "s/^[[:space:]]*$1=[[:space:]]*\([^[:space:]]*\).*/\1/p" "$conf" | tail -1
}

# The extraction directory is named after the catalog codename, which has a region suffix outside
# China (nezha_global); the version ends with the region (OS4.0.5.0.XPACNXM).
hyos_donor_dir() {
    local base=${1:-"${HYOS_OUT_DIR:?}/extract"} dev region version d
    local -a found=()
    dev=$(hyos_donor_value DEVICE) && region=$(hyos_donor_value REGION) && version=$(hyos_donor_value VERSION) || return 1
    [[ $dev =~ ^[a-z0-9_]+$ ]] || { echo "Error: $HYOS_PLAT_HYPEROS_CONFIG: DEVICE missing or invalid." >&2; return 1; }
    for d in "$base/hyperos/$dev"/* "$base/hyperos/${dev}_"*/*; do
        [[ -d $d/fs ]] || continue
        case ${version:-latest} in
            latest) [[ ${d##*/} == *"$region" ]] || continue ;;
            *) [[ ${d##*/} == "$version" ]] || continue ;;
        esac
        found+=("$d")
    done
    (( ${#found[@]} == 1 )) || {
        echo "Error: expected one HyperOS extraction of $dev ${region:-any region} ${version:-latest} in $base/hyperos ($HYOS_PLAT_HYPEROS_CONFIG); found: ${#found[@]}${found[*]:+ (${found[*]##*/})}." >&2; return 1; }
    printf '%s' "${found[0]}"
}

# Keys that may differ between devices that share one ROM; everything else goes into the images.
_HYOS_SHARED_MAY_DIFFER=' DEVICE NAME MODEL PRODUCT_MODEL MAINTAINER MAINTAINER_CONTACT INHERITS SHARED_DEVICES SHARED_TABLE PACKAGE_NAME KERNEL_DEVICE_FRAGMENT KERNEL_DTBO_TABLE '

# _hyos_shared_keys: the loaded device's other keys and its module layers that exist, sorted.
_hyos_shared_keys() {
    local v l
    for v in "${!HYOS_DEV_@}"; do
        [[ $_HYOS_SHARED_MAY_DIFFER == *" ${v#HYOS_DEV_} "* || -z ${!v} ]] || printf '%s=%s\n' "${v#HYOS_DEV_}" "${!v}"
    done
    while IFS= read -r l; do [[ ! -d $l/port ]] || printf 'module layer %s\n' "${l#"$HYOS_ROOT_DIR/"}/port"; done <<< "$HYOS_DEVICE_LAYERS"
}
_hyos_shared_row() {
    printf '%s|%s|%s|%s|%s|%s' "$HYOS_DEV_DEVICE" "$HYOS_DEV_NAME" "$HYOS_DEV_MODEL" "${HYOS_DEV_PRODUCT_MODEL:-}" \
        "$HYOS_DEV_KERNEL_DEVICE_FRAGMENT" "$HYOS_DEV_KERNEL_DTBO_TABLE"
}
# _hyos_shared_table DEVICE: checks SHARED_DEVICES and exports HYOS_DEV_SHARED_TABLE.
_hyos_shared_table() {
    local d=$1 other table own theirs row models
    [[ ${HYOS_DEV_PACKAGE_NAME:-x} =~ ^[A-Za-z0-9]+$ ]] || { echo "Error: devices/$d/device.conf: PACKAGE_NAME may only have letters and digits." >&2; return 1; }
    table=$(_hyos_shared_row)
    if [[ -n ${HYOS_DEV_SHARED_DEVICES:-} ]]; then
        own=$(_hyos_shared_keys)
        for other in $HYOS_DEV_SHARED_DEVICES; do
            [[ $other != "$d" ]] && hyos_device_valid "$other" || { echo "Error: devices/$d/device.conf: SHARED_DEVICES: $other is not another device." >&2; return 1; }
            theirs=$(hyos_load_device "$other" && _hyos_shared_keys) || return 1
            [[ $own == "$theirs" ]] || {
                echo "Error: devices/$d/device.conf: $other cannot share this ROM; these settings differ:" >&2
                diff <(printf '%s\n' "$own") <(printf '%s\n' "$theirs") | grep '^[<>]' >&2 || true
                return 1
            }
            row=$(hyos_load_device "$other" && _hyos_shared_row) || return 1
            table+=$'\n'$row
        done
        models=$(cut -d'|' -f3 <<< "$table")
        [[ $(sort -u <<< "$models" | wc -l) == $(wc -l <<< "$table") && $(cut -d'|' -f4 <<< "$table" | grep . | sort -u | wc -l) == $(wc -l <<< "$table") ]] ||
            { echo "Error: devices/$d/device.conf: devices that share a ROM need their own MODEL and PRODUCT_MODEL." >&2; return 1; }
    fi
    export HYOS_DEV_SHARED_TABLE=$table
}

hyos_shared_models() { cut -d'|' -f3 <<< "$HYOS_DEV_SHARED_TABLE"; }
hyos_package_name() { printf '%s' "${HYOS_DEV_PACKAGE_NAME:-$HYOS_DEV_DEVICE}"; }

hyos_module_dir() {
    local rel=$1 dir found=''
    [[ $rel == */* && -n ${HYOS_PLATFORM_DIR:-} ]] || { echo "Error: hyos_module_dir: pass partition/name after hyos_load_device." >&2; return 1; }
    [[ ! -d $HYOS_ROOT_DIR/port/$rel ]] || found=$HYOS_ROOT_DIR/port/$rel
    [[ ! -d $HYOS_PLATFORM_DIR/port/$rel ]] || found=$HYOS_PLATFORM_DIR/port/$rel
    while IFS= read -r dir; do
        [[ -z $dir || ! -d $dir/port/$rel ]] || found=$dir/port/$rel
    done <<< "$HYOS_DEVICE_LAYERS"
    [[ -n $found ]] || { echo "Error: module $rel not found in any layer of $HYOS_DEV_DEVICE." >&2; return 1; }
    printf '%s' "$found"
}

hyos_catalog() {
    local key=$1 var
    case $key in
        KERNEL_*) var="${HYOS_PLAT_KERNEL_CATALOG}_${key#KERNEL_}" ;;
        VENDOR_*) var="${HYOS_DEV_VENDOR_CATALOG}_${key#VENDOR_}" ;;
        *) echo "Error: hyos_catalog: unknown key $key." >&2; return 1 ;;
    esac
    [[ -n ${!var:-} ]] || { echo "Error: $var missing from scripts/dependencies.sh." >&2; return 1; }
    printf '%s' "${!var}"
}
