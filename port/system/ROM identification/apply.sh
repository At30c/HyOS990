#!/usr/bin/env bash
# ro.hyos.* props (model from ShitStockMod's unica/patches/__props, Salvo Giangreco,
# GPL-3.0-or-later; version from the At30c/ShitStockModOrSomething fork):
#   ro.hyos.device     actual device codename (y2s, y2slte); HyperOS says nezha
#   ro.hyos.maintainer device maintainer (device.conf MAINTAINER)
#   ro.hyos.model      marketing model (device.conf PRODUCT_MODEL: SM-G986B, SM-G985F)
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
# Marketing model from devices/<device>/device.conf (PRODUCT_MODEL).
model=${HYOS_DEV_PRODUCT_MODEL:-}
[[ -n $model ]] || fail "PRODUCT_MODEL missing from devices/$HYOS_DEVICE/device.conf."
grep -q '^ro\.hyos\.' "$prop" && fail 'build.prop already has ro.hyos.* props (applied twice?)'
grep -q '^ro\.hyos\.' "$ctx" && fail 'plat_property_contexts already declares ro.hyos.*'
{
    printf '\n# HyOS990: ROM and device identification (port/system/ROM identification)\n'
    printf 'ro.hyos.device=%s\n' "$HYOS_DEVICE"
    printf 'ro.hyos.maintainer=%s\n' "${HYOS_DEV_MAINTAINER:?MAINTAINER missing from device.conf}"
    printf 'ro.hyos.model=%s\n' "$model"
} >> "$prop"
for p in device maintainer model version codename timestamp ota.manifest; do
    printf 'ro.hyos.%s u:object_r:build_prop:s0 exact string\n' "$p"
done >> "$ctx"
