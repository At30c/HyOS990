#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Test of the ROM stamp (scripts/stamp_rom.sh) and of the system/ROM identification module.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d); trap 'rm -rf "$work"' EXIT
failed() { printf 'FAILED: %s\n' "$*" >&2; exit 1; }
M="$ROOT/port/system/ROM identification"

# Module: device props and contexts, on both targets; reapplication is refused.
for target in y2s:SM-G986B y2slte:SM-G985F; do
    dev=${target%%:*} model=${target#*:}
    p="$work/$dev/fs/system"; mkdir -p "$p/system/etc/selinux"
    printf 'ro.build.version.incremental=OS4\n' > "$p/system/build.prop"
    printf 'ro.build.fingerprint u:object_r:build_prop:s0 exact string\n' > "$p/system/etc/selinux/plat_property_contexts"
    cp -r "$M/files/." "$p/"
    if HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev bash "$M/apply.sh" 2>/dev/null; then failed "accepted without PRODUCT_MODEL in $dev"; fi
    HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev HYOS_DEV_PRODUCT_MODEL=$model HYOS_DEV_MAINTAINER=At30c bash "$M/apply.sh"
    grep -qx "ro.hyos.device=$dev" "$p/system/build.prop" || failed "ro.hyos.device in $dev"
    grep -qx "ro.hyos.model=$model" "$p/system/build.prop" || failed "ro.hyos.model in $dev"
    grep -qx "ro.hyos.maintainer=At30c" "$p/system/build.prop" || failed "ro.hyos.maintainer in $dev"
    [[ $(grep -c '^ro\.hyos\.' "$p/system/etc/selinux/plat_property_contexts") == 7 ]] || failed "contexts in $dev"
    if HYOS_PARTITION_DIR=$p HYOS_DEVICE=$dev HYOS_DEV_PRODUCT_MODEL=$model HYOS_DEV_MAINTAINER=At30c bash "$M/apply.sh" 2>/dev/null; then failed "reapplication accepted in $dev"; fi
done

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
grep -qx 'model=SM-G985F' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info model'
grep -qx 'maintainer=At30c' "$port/fs/system/system/etc/hyos_build_info.txt" || failed 'build_info maintainer'
# OTA manifest: {device} replaced, without duplicates; empty removes it; non-https URL refused.
printf 'VERSION=1.2.4\nCODENAME=Test\nOTA_MANIFEST=https://example.invalid/ota-{device}.json\n' > "$conf"
for ts in 2100 2200; do HYOS_VERSION_CONF=$conf bash "$ROOT/scripts/stamp_rom.sh" --port "$port" --device y2slte --timestamp $ts 2>/dev/null; done
[[ $(grep -c '^ro\.hyos\.ota\.manifest=' "$prop") == 1 ]] || failed 'duplicated manifest'
grep -qx 'ro.hyos.ota.manifest=https://example.invalid/ota-y2slte.json' "$prop" || failed 'manifest'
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
