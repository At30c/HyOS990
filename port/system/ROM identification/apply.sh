#!/usr/bin/env bash
# ro.hyos.* props (model from ShitStockMod's unica/patches/__props, Salvo Giangreco,
# GPL-3.0-or-later; version from the At30c/ShitStockModOrSomething fork):
#   ro.hyos.build_device  device.conf this ROM was built with (y2slte)
#   ro.hyos.maintainer device maintainer (device.conf MAINTAINER)
#   ro.hyos.device     actual device codename (y2s, y2slte); HyperOS says nezha    } set by init from
#   ro.hyos.model      marketing model (device.conf PRODUCT_MODEL: SM-G986B...)    } ro.boot.em.model
#   ro.hyos.version    ROM version (configs/version.conf)          } stamped on every build
#   ro.hyos.codename   version codename, if any                    } by the images stage
#   ro.hyos.timestamp  build time (base for the OTAs)              } (scripts/stamp_rom.sh)
#   ro.hyos.ota.manifest  OTA manifest URL (Updater module)
# All are declared here as build_prop "exact string", readable by everyone.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
prop="$HYOS_PARTITION_DIR/system/build.prop"
ctx="$HYOS_PARTITION_DIR/system/etc/selinux/plat_property_contexts"
[[ -f $prop && -f $ctx ]] || fail 'system build.prop or plat_property_contexts missing.'
grep -q '^ro\.hyos\.' "$prop" && fail 'build.prop already has ro.hyos.* props (applied twice?)'
grep -q '^ro\.hyos\.' "$ctx" && fail 'plat_property_contexts already declares ro.hyos.*'
{
    printf '\n# HyOS990: ROM and device identification (port/system/ROM identification)\n'
    printf 'ro.hyos.build_device=%s\n' "$HYOS_DEVICE"
    printf 'ro.hyos.maintainer=%s\n' "${HYOS_DEV_MAINTAINER:?MAINTAINER missing from device.conf}"
} >> "$prop"
for p in build_device device maintainer model version codename timestamp ota.manifest; do
    printf 'ro.hyos.%s u:object_r:build_prop:s0 exact string\n' "$p"
done >> "$ctx"

# One ROM can serve several models (device.conf SHARED_DEVICES, scripts/device.sh), so the phone names
# itself at boot: S-Boot passes the model as androidboot.em.model (also after the ShitBootloader kexec).
# An unknown or missing model falls back to the device of the build, so the Updater keeps working.
table=${HYOS_DEV_SHARED_TABLE:-}
[[ -n $table ]] || fail "HYOS_DEV_SHARED_TABLE missing (devices/$HYOS_DEVICE/device.conf not loaded)."
rc="$HYOS_PARTITION_DIR/system/etc/init/hyos990-device.rc"
mkdir -p -- "${rc%/*}"
names() { printf '    setprop ro.hyos.device %s\n    setprop ro.hyos.model %s\n' "$1" "$2"; }
{
    printf '# HyOS990: device identification (port/system/ROM identification, generated)\n'
    while IFS='|' read -r dev _ _ model _; do
        [[ -n $model ]] || fail "PRODUCT_MODEL missing from devices/$dev/device.conf."
        printf 'on early-init && property:ro.boot.em.model=%s\n' "$model"
        names "$dev" "$model"
        printf '\n'
    done <<< "$table"
    IFS='|' read -r dev _ _ model _ <<< "$table"
    printf 'on init && property:ro.hyos.device=""\n'
    names "$dev" "$model"
} > "$rc"
