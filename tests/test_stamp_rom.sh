#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the ROM stamp (scripts/stamp_rom.sh) and of the system/ROM identification module.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
M="$ROOT/port/system/ROM identification"

# Module: ROM props and contexts, model read at boot; reapplication is refused. y2slte serves y2s too.
source "$ROOT/scripts/device.sh"
for dev in y2s y2slte; do
    p="$work/$dev/fs/system"; mkdir -p "$p/system/etc/selinux"
    printf "ro.build.version.incremental=OS4\n" > "$p/system/build.prop"
    printf "ro.build.fingerprint u:object_r:build_prop:s0 exact string\n" > "$p/system/etc/selinux/plat_property_contexts"
    cp -r "$M/files/." "$p/"
    if HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev HYOS_DEV_MAINTAINER=At30c HYOS_DEV_SHARED_TABLE="$dev|N|M||f|t" bash "$M/apply.sh" 2>/dev/null; then failed "accepted without PRODUCT_MODEL in $dev"; fi
    printf "ro.build.version.incremental=OS4\n" > "$p/system/build.prop"
    printf "ro.build.fingerprint u:object_r:build_prop:s0 exact string\n" > "$p/system/etc/selinux/plat_property_contexts"
    hyos_load_device "$dev"
    HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev bash "$M/apply.sh"
    grep -qx "ro.hyos.build_device=$dev" "$p/system/build.prop" || failed "ro.hyos.build_device in $dev"
    if grep -qE "^ro\.hyos\.(device|model)=" "$p/system/build.prop"; then failed "fixed model in $dev"; fi
    grep -qx "ro.hyos.maintainer=At30c" "$p/system/build.prop" || failed "ro.hyos.maintainer in $dev"
    [[ $(grep -c "^ro\.hyos\." "$p/system/etc/selinux/plat_property_contexts") == 8 ]] || failed "contexts in $dev"
    if HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev bash "$M/apply.sh" 2>/dev/null; then failed "reapplication accepted in $dev"; fi
done
# boot_names RC EM_MODEL: what init would set (early-init triggers, then the fallback).
boot_names() {
    awk -v em="$2" "
        /^on early-init/ { hit = (\$0 == \"on early-init && property:ro.boot.em.model=\" em) }
        /^on init/ { hit = (dev == \"\") }
        /setprop ro.hyos.device/ && hit { if (dev != \"\") exit 1; dev = \$3 }
        /setprop ro.hyos.model/ && hit { model = \$3 }
        END { print dev, model }" "$1"
}
rc="$work/y2slte/fs/system/system/etc/init/hyos990-device.rc"
[[ $(boot_names "$rc" SM-G985F) == "y2slte SM-G985F" ]] || failed "LTE name"
[[ $(boot_names "$rc" SM-G986B) == "y2s SM-G986B" ]] || failed "5G name"
[[ $(boot_names "$rc" SM-X) == "y2slte SM-G985F" ]] || failed "unknown model must fall back to the build device"
rc="$work/y2s/fs/system/system/etc/init/hyos990-device.rc"
[[ $(boot_names "$rc" SM-G986B) == "y2s SM-G986B" ]] || failed "single device name"
if grep -q G985F "$rc"; then failed "y2s build names another model"; fi

# Stamp: version, optional codename, timestamp, without duplicates.
port="$work/y2slte" conf="$work/version.conf"
printf 'VERSION=1.2.3\nCODENAME=\n' > "$conf"
HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp 1000 2>/dev/null
prop="$port/fs/system/system/build.prop"
grep -qx 'ro.hyos.version=1.2.3' "$prop" || failed 'version'
grep -qx 'ro.hyos.timestamp=1000' "$prop" || failed 'timestamp'
grep -q '^ro.hyos.codename=' "$prop" && failed 'empty codename written'
printf 'VERSION=1.2.4\nCODENAME=Test\n' > "$conf"
HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp 2000 2>/dev/null
[[ $(grep -c '^ro\.hyos\.version=' "$prop") == 1 && $(grep -c '^ro\.hyos\.timestamp=' "$prop") == 1 ]] || failed 'duplicated props'
grep -qx 'ro.hyos.version=1.2.4' "$prop" && grep -qx 'ro.hyos.codename=Test' "$prop" && grep -qx 'ro.hyos.timestamp=2000' "$prop" || failed 'restamp'
grep -qx 'device=y2slte' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info'
grep -qx 'devices=y2slte y2s' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info devices'
grep -qx 'model=SM-G985F SM-G986B' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info model'
grep -qx 'maintainer=At30c' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info maintainer'
# OTA manifest: {device} kept for the Updater, without duplicates; empty removes it; non-https URL refused.
printf 'VERSION=1.2.4\nCODENAME=Test\nOTA_MANIFEST=https://example.invalid/ota-{device}.json\n' > "$conf"
for ts in 2100 2200; do HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp $ts 2>/dev/null; done
[[ $(grep -c '^ro\.hyos\.ota\.manifest=' "$prop") == 1 ]] || failed 'duplicated manifest'
grep -qx 'ro.hyos.ota.manifest=https://example.invalid/ota-{device}.json' "$prop" || failed 'manifest'
printf 'VERSION=1.2.4\nCODENAME=Test\nOTA_MANIFEST=http://example.invalid/x.json\n' > "$conf"
if HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp 2300 2>/dev/null; then failed 'http manifest accepted'; fi
printf 'VERSION=1.2.4\nCODENAME=Test\nOTA_MANIFEST=\n' > "$conf"
HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp 2000 2>/dev/null
grep -q '^ro\.hyos\.ota\.manifest=' "$prop" && failed 'empty manifest written'
# Wrong device and invalid version are refused.
if HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2s --timestamp 3000 2>/dev/null; then failed 'wrong device accepted'; fi
printf 'VERSION=1.2\n' > "$conf"
if HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp 3000 2>/dev/null; then failed 'invalid version accepted'; fi
grep -qx 'ro.hyos.timestamp=2000' "$prop" || failed 'refusal changed build.prop'
echo 'test_stamp_rom: ok'
