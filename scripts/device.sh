#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: devices and platforms (01/12/2026). By At30c, GPL-3.0-or-later.
#
# Sourced by the build scripts. Each device has devices/<device>/device.conf and belongs to a
# platform with platforms/<platform>/platform.conf. Both are read line by line as KEY=VALUE (never
# executed, like module.conf) into HYOS_DEV_<KEY> and HYOS_PLAT_<KEY>. Port modules come in three
# layers, applied together by priority: base (port/, every device), platform
# (platforms/<platform>/port/) and device (devices/<device>/port/); a module of a later layer
# replaces the one with the same partition/name of an earlier layer. See docs/porting.md.
#
# Functions:
#   hyos_devices             prints the device names, one per line
#   hyos_device_valid NAME   status 0 when devices/NAME/device.conf exists
#   hyos_load_device NAME    loads both files (fails on a missing or invalid one)
#   hyos_catalog KEY         value of <catalog>_<KEY> from scripts/dependencies.sh, for
#                            KERNEL_* (platform KERNEL_CATALOG) or VENDOR_* (device VENDOR_CATALOG)
[[ -n ${HYOS_DEVICE_LIB:-} ]] && return 0
HYOS_DEVICE_LIB=1
HYOS_ROOT_DIR=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)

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
    local d=$1
    hyos_device_valid "$d" || { echo "Error: unknown device '$d' (available: $(hyos_devices | tr '\n' ' '))." >&2; return 1; }
    _hyos_read_conf "$HYOS_ROOT_DIR/devices/$d/device.conf" HYOS_DEV DEVICE MODEL PLATFORM VENDOR_CATALOG \
        VENDOR_CODENAME KERNEL_DEVICE_FRAGMENT KERNEL_DTBO_TABLE DTBO_NAME || return 1
    [[ $HYOS_DEV_DEVICE == "$d" ]] || { echo "Error: devices/$d/device.conf says DEVICE=$HYOS_DEV_DEVICE." >&2; return 1; }
    [[ $HYOS_DEV_PLATFORM =~ ^[a-z0-9_]+$ ]] || { echo "Error: invalid PLATFORM in devices/$d/device.conf." >&2; return 1; }
    _hyos_read_conf "$HYOS_ROOT_DIR/platforms/$HYOS_DEV_PLATFORM/platform.conf" HYOS_PLAT PLATFORM KERNEL_CATALOG \
        KERNEL_TREE KERNEL_DEFCONFIG KERNEL_PATCHES KERNEL_DTB_TABLE KERNEL_DTB_DIR KERNEL_DTBO_DIR \
        SUPER_SIZE SUPER_GROUP SUPER_GROUP_SIZE AVB_DIR AVB_VBMETA || return 1
    [[ $HYOS_PLAT_PLATFORM == "$HYOS_DEV_PLATFORM" ]] || { echo "Error: platform.conf of $HYOS_DEV_PLATFORM says PLATFORM=$HYOS_PLAT_PLATFORM." >&2; return 1; }
    export HYOS_DEVICE_DIR="$HYOS_ROOT_DIR/devices/$d" HYOS_PLATFORM_DIR="$HYOS_ROOT_DIR/platforms/$HYOS_DEV_PLATFORM"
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
