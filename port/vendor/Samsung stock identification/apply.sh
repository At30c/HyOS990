#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail

source_file="$HYOS_EXTRACT_HYPEROS/fs/vendor/build.prop"
# A MediaTek split build (rodin) has two blocks in its vendor and odm build.prop: the HAL image ("alps",
# mgvi_64_64only_armv82) and then the device; init keeps the last value of a repeated key, so the last one is
# taken here too.
[[ -f $source_file ]] || { echo "HyperOS vendor identification missing: $source_file" >&2; exit 1; }
fields=(brand device manufacturer model name)
declare -A values
for field in "${fields[@]}"; do
    mapfile -t found < <(awk -v key="ro.product.vendor.$field=" '
        index($0, key) == 1 { sub(/\r$/, ""); print substr($0, length(key)+1) }
    ' "$source_file")
    (( ${#found[@]} )) && [[ -n ${found[-1]} ]] || {
        echo "HyperOS identification missing: $field" >&2
        exit 1
    }
    values[$field]=${found[-1]}
done

# The LineageOS 24.0 vendor base has no odm partition.
identity_parts=(vendor)
[[ ! -d $HYOS_PORT_DIR/odm ]] || identity_parts+=(odm)
declare -A fingerprints
for partition in "${identity_parts[@]}"; do
    prop="$HYOS_EXTRACT_HYPEROS/fs/$partition/build.prop"
    if [[ -f $HYOS_EXTRACT_HYPEROS/fs/$partition/etc/build.prop ]]; then
        prop="$HYOS_EXTRACT_HYPEROS/fs/$partition/etc/build.prop"
    fi
    [[ -r $prop ]] || { printf 'HyperOS build.prop missing: %s\n' "$prop" >&2; exit 1; }
    key="ro.$partition.build.fingerprint="
    mapfile -t found < <(awk -v key="$key" '
        index($0, key) == 1 { sub(/\r$/, ""); print substr($0, length(key)+1) }
    ' "$prop")
    (( ${#found[@]} )) && [[ -n ${found[-1]} ]] || {
        printf 'HyperOS fingerprint missing: %s\n' "$key" >&2
        exit 1
    }
    fingerprints[$partition]=${found[-1]}
done

for partition in "${identity_parts[@]}"; do
    file="$HYOS_PORT_DIR/$partition/build.prop"
    if [[ -f $HYOS_PORT_DIR/$partition/etc/build.prop ]]; then
        file="$HYOS_PORT_DIR/$partition/etc/build.prop"
    fi
    [[ -f $file && ! -L $file ]] || {
        echo "Invalid properties file: $file" >&2
        exit 1
    }
    temporary=$(mktemp "$HYOS_BUILD_DIR/identity.XXXXXX")
    prefix="ro.product.$partition."
    key="ro.$partition.build.fingerprint"
    perl -0pe 's/^#\r?\n# BOOTIMAGE_BUILD_PROPERTIES\r?\n#\r?\n//mg' "$file" |
    awk -F '=' -v p="$prefix" -v fingerprint="$key" -v partition="$partition" '
        partition == "vendor" && ($1 == p "brand" || $1 == p "device" ||
        $1 == p "manufacturer" || $1 == p "model" || $1 == p "name") { next }
        $1 == fingerprint { next }
        $1 == "ro.vendor.build.version.incremental" ||
        $1 == "ro.odm.build.version.incremental" ||
        $1 == "ro.bootimage.build.date" ||
        $1 == "ro.bootimage.build.date.utc" ||
        $1 == "ro.bootimage.build.fingerprint" { next }
        { print }
    ' > "$temporary"
    if [[ $partition == vendor ]]; then
        for field in "${fields[@]}"; do
            printf '%s%s=%s\n' "$prefix" "$field" "${values[$field]}"
        done >> "$temporary"
    fi
    printf '%s=%s\n' "$key" "${fingerprints[$partition]}" >> "$temporary"
    if ! cmp -s "$temporary" "$file"; then
        chmod --reference="$file" "$temporary"
        mv -- "$temporary" "$file"
    else
        rm -f -- "$temporary"
    fi
done
