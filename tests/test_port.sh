#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# scripts/port.sh tests with synthetic extractions and modules (names with spaces).
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
SCRIPT="$ROOT/scripts/port.sh"
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
export HYOS_OUT_DIR="$work/out"
# Mock of scripts/sign_apk.sh: "signs" by appending a line with the key.
cat > "$work/sign.sh" <<'SH'
#!/usr/bin/env bash
case $1 in
    key-id) echo "${TEST_KEY:-k1}" ;;
    sign) echo "signed:${TEST_KEY:-k1}" >> "$2" ;;
    *) exit 1 ;;
esac
SH
chmod +x "$work/sign.sh"
export HYOS_SIGN_TOOL="$work/sign.sh"
expect_fail() { if "$@" > "$work/failure.log" 2>&1; then echo "FAILED: should have failed: $*" >&2; exit 1; fi; }

# Synthetic extractions: HyperOS (system, product) and the LineageOS 24.0 y2s vendor (vendor, odm),
# at the pinned version port.sh looks for.
h="$HYOS_OUT_DIR/extract/hyperos/nezha/OS9.0.0.0.TESTCNXM"
lineage_version=$(sed -n 's/^HYOS_LINEAGE_VENDOR_VERSION=//p' "$ROOT/scripts/dependencies.sh")
s="$HYOS_OUT_DIR/extract/lineage/y2s/$lineage_version"
mkdir -p "$h/fs/system/system/bin" "$h/fs/system/system/app/Old" "$h/fs/product/etc" "$h/config" \
    "$s/fs/vendor/etc" "$s/fs/vendor/bin" "$s/config"
printf 'ro.system.x=1\nro.delete=1\n' > "$h/fs/system/system/build.prop"
printf 'ro.product.y=1\n' > "$h/fs/product/etc/build.prop"
printf 'old\n' > "$h/fs/system/system/app/Old/Old.apk"
printf 'ro.vendor.z=1\n' > "$s/fs/vendor/build.prop"
printf ' 0 0 755 capabilities=0x0\nsystem 0 0 755 capabilities=0x0\nsystem/bin 0 2000 755 capabilities=0x0\nsystem/app 0 0 755 capabilities=0x0\nsystem/app/Old 0 0 755 capabilities=0x0\nsystem/app/Old/Old.apk 0 0 644 capabilities=0x0\n' > "$h/config/fs_config-system"
printf '/ u:object_r:rootfs:s0\n/system u:object_r:system_file:s0\n/system/bin u:object_r:system_file:s0\n/system/app/Old u:object_r:system_file:s0\n/system/app/Old/Old\\.apk u:object_r:system_file:s0\n' > "$h/config/file_context-system"
printf 'product 0 0 755 capabilities=0x0\nproduct/etc 0 0 755 capabilities=0x0\n' > "$h/config/fs_config-product"
printf '/product u:object_r:system_file:s0\n' > "$h/config/file_context-product"
printf 'vendor 0 0 755 capabilities=0x0\nvendor/bin 0 2000 755 capabilities=0x0\n' > "$s/config/fs_config-vendor"
printf '/vendor u:object_r:vendor_file:s0\n/vendor/bin u:object_r:vendor_hal_file:s0\n' > "$s/config/file_context-vendor"

m="$work/port"
mkdir -p "$m"
printf 'system=hyperos\nproduct=hyperos\nvendor=lineage\n' > "$work/port.conf"
mk() { mkdir -p "$m/$1"; printf '%s\n' "${@:2}" > "$m/$1/module.conf"; }
# Low priority, but requires the vendor module first (cross-partition dependency).
mk 'system/Remove old apps' 'PRIORITY=10' 'AFTER=vendor/Vendor base' 'DESCRIPTION=deletes app'
printf 'system/app/Old\n' > "$m/system/Remove old apps/remove.txt"
mk 'vendor/Vendor base' 'PRIORITY=90'
mkdir -p "$m/vendor/Vendor base/files/bin"
printf '#!/bin/sh\n' > "$m/vendor/Vendor base/files/bin/hal-new"
mk 'system/System props' 'PRIORITY=20' 'BEFORE=Remove old apps'
printf 'ro.system.x=2\n-ro.delete\nro.new=yes with space\n@system/etc/extra.prop\nro.extra=1\n' > "$m/system/System props/props.txt"
mk 'product/LTE only' 'DEVICES=y2slte'
mk 'product/Disabled' 'ENABLED=false'
mk 'product/Uses disabled' 'AFTER=Disabled' 'PRIORITY=5'
cat > "$m/product/Uses disabled/apply.sh" <<'SH'
echo module-noise-out
echo module-noise-err >&2
touch "$HYOS_PARTITION_DIR/etc/apply-marker"
echo x >> "$HYOS_BUILD_DIR/runs"
cp "$HYOS_BUILD_DIR/runs" "$HYOS_PARTITION_DIR/etc/runs"
mkdir -p "$HYOS_BUILD_DIR/context-overrides"
printf '/product/etc/apply-marker u:object_r:system_config_file:s0\n' > "$HYOS_BUILD_DIR/context-overrides/product.txt"
SH
mk 'system/Own context' 'PRIORITY=30'
# Without PRIORITY: goes to the end ("A first" would be first in alphabetical order),
# unless a module with a priority depends on it ("Prerequisite without priority").
mk 'system/A first without priority' 'DESCRIPTION=no priority'
mk 'system/Prerequisite without priority'
printf 'AFTER=system/Prerequisite without priority\n' >> "$m/system/Own context/module.conf"
mkdir -p "$m/system/Own context/files/system/etc"
printf 'x\n' > "$m/system/Own context/files/system/etc/new.conf"
printf '/system/etc/new\\.conf u:object_r:system_config_file:s0\n' > "$m/system/Own context/file_contexts.txt"

# Order: Uses disabled (5) and Props (20) are free; Remove (10) waits for the vendor (90).
"$SCRIPT" plan --base "$work/port.conf" --modules "$m" 2> "$work/plan.err" > /dev/null
grep -E '^  [0-9]+\.' "$work/plan.err" | sed -E 's/^  [0-9]+\. \[[^]]*\] //; s/ — .*//' > "$work/order"
printf '%s\n' 'product/Uses disabled' 'system/System props' 'vendor/Vendor base' 'system/Remove old apps' \
    'system/Prerequisite without priority' 'system/Own context' 'system/A first without priority' | diff - "$work/order"
grep -q '\[no priority, inherited 30\] system/Prerequisite without priority' "$work/plan.err"
grep -q '\[90, inherited 10\] vendor/Vendor base' "$work/plan.err"
grep -q '\[no priority\] system/A first without priority' "$work/plan.err"
grep -q 'is disabled; dependency ignored' "$work/plan.err"
! grep -q 'LTE only' "$work/order"
echo 'OK: priority order, cross-partition AFTER/BEFORE, names with spaces, DEVICES and ENABLED'

"$SCRIPT" build --base "$work/port.conf" --modules "$m" > "$work/build.out" 2> "$work/build.err" || { cat "$work/build.err" >&2; exit 1; }
p="$HYOS_OUT_DIR/port/y2s"
[[ $(cat "$work/build.out") == "$p" && -f $p/state/applied && ! -e $p/state/incomplete ]]
[[ ! -e $p/fs/system/system/app/Old ]]
! grep -q 'Old' "$p/config/fs_config-system" "$p/config/file_context-system"
grep -qx 'ro.system.x=2' "$p/fs/system/system/build.prop"
! grep -q 'ro.delete' "$p/fs/system/system/build.prop"
grep -qx 'ro.new=yes with space' "$p/fs/system/system/build.prop"
grep -qx 'ro.extra=1' "$p/fs/system/system/etc/extra.prop"
grep -qx 'vendor/bin/hal-new 0 2000 755 capabilities=0x0' "$p/config/fs_config-vendor"
grep -qx '/vendor/bin/hal-new u:object_r:vendor_hal_file:s0' "$p/config/file_context-vendor"
grep -qx '/system/etc/new\\.conf u:object_r:system_config_file:s0' "$p/config/file_context-system"
[[ $(grep -c 'new\\.conf' "$p/config/file_context-system") == 1 ]]
[[ -f "$p/fs/product/etc/apply-marker" ]]
grep -qx 'product/etc/apply-marker 0 0 644 capabilities=0x0' "$p/config/fs_config-product"
grep -Fqx '/product/etc/apply-marker u:object_r:system_config_file:s0' "$p/config/file_context-product"
grep -q '^## system/Remove old apps' "$p/manifest.txt"
# The source base was not changed.
[[ -f $h/fs/system/system/app/Old/Old.apk ]] && grep -qx 'ro.system.x=1' "$h/fs/system/system/build.prop"
# Module script output (02/01/2027): in the module log and the run log, not on the terminal.
! grep -q 'module-noise' "$work/build.out" "$work/build.err"
grep -qx 'module-noise-out' "$p"/state/mod/*/apply.log
grep -qx 'module-noise-err' "$p"/state/mod/*/apply.log
grep -qx 'module-noise-out' "$(ls -t "$HYOS_OUT_DIR"/logs/port/*.log | head -1)"
# The module list: one line on the terminal of a build, the whole list in its log.
grep -q '^Application order: 7 modules, device y2s (list in the log' "$work/build.err"
! grep -qE '^  [0-9]+\. \[' "$work/build.err"
grep -qx '  1\. \[5\] product/Uses disabled' "$(ls -t "$HYOS_OUT_DIR"/logs/port/*.log | head -1)"
echo 'OK: remove, files, props (with @ and -), fs_config/file_context, apply.sh and manifest'

# --- Incremental ---------------------------------------------------------------
B() { "$SCRIPT" build --base "$work/port.conf" --modules "$m" "$@" > /dev/null 2> "$work/inc.err" || { cat "$work/inc.err" >&2; exit 1; }; }
# No changes: nothing is recopied or reapplied; a loose file in the work_dir survives.
touch "$p/fs/system/loose-in-work-dir"
B
grep -q 'Modules kept unchanged: 7; to redo: 0' "$work/inc.err"
! grep -q 'full copy' "$work/inc.err"
[[ -f $p/fs/system/loose-in-work-dir ]]
[[ $(wc -l < "$p/fs/product/etc/runs") == 1 ]]
echo 'OK: second run without copy or reapplication'
# Changed module: only it (and the earlier one touching the same build.prop) is redone.
mk 'system/Extra props' 'PRIORITY=60'
printf 'ro.extra.final=1\n' > "$m/system/Extra props/props.txt"
B
grep -q 'to redo: 2' "$work/inc.err"
grep -qx 'ro.extra.final=1' "$p/fs/system/system/build.prop"
printf 'ro.extra.final=2\n' > "$m/system/Extra props/props.txt"; touch -d '+1 min' "$m/system/Extra props/props.txt"
B
grep -qx 'ro.extra.final=2' "$p/fs/system/system/build.prop"
grep -qx 'ro.system.x=2' "$p/fs/system/system/build.prop"
grep -q 'system/System props' "$work/inc.err"
! grep -q 'product/Uses disabled' "$work/inc.err"
[[ $(wc -l < "$p/fs/product/etc/runs") == 1 ]]
echo 'OK: changed module redone, with the earlier one touching the same file'
# device.conf/platform.conf keys: ${HYOS_DEV_<KEY>}/${HYOS_PLAT_<KEY>} in props.txt expand; an unset
# key fails; a changed value redoes only the modules that use it (sandbox copy of the builder).
printf 'ro.extra.final=2\nro.test.density=${HYOS_DEV_PANEL_DENSITY}\nro.test.model=${HYOS_DEV_PRODUCT_MODEL}-${HYOS_PLAT_RESCUE_PARTITION}\n' > "$m/system/Extra props/props.txt"
touch -d '+2 min' "$m/system/Extra props/props.txt"
B
grep -qx 'ro.test.density=588' "$p/fs/system/system/build.prop"
grep -qx 'ro.test.model=SM-G986B-prism' "$p/fs/system/system/build.prop"
sandbox="$work/root"
mkdir -p "$sandbox"
cp -a "$ROOT/scripts" "$ROOT/configs" "$ROOT/devices" "$ROOT/platforms" "$sandbox/"
sed -i 's/^PANEL_DENSITY=.*/PANEL_DENSITY=600/' "$sandbox/devices/y2s/device.conf"
"$sandbox/scripts/port.sh" build --base "$work/port.conf" --modules "$m" > /dev/null 2> "$work/inc.err" || { cat "$work/inc.err" >&2; exit 1; }
grep -qx 'ro.test.density=600' "$p/fs/system/system/build.prop"
# Same values again: nothing to redo (the key values are a stable part of the module hash).
"$sandbox/scripts/port.sh" build --base "$work/port.conf" --modules "$m" > /dev/null 2> "$work/inc.err" || { cat "$work/inc.err" >&2; exit 1; }
grep -q 'to redo: 0' "$work/inc.err"
printf 'ro.bad=${HYOS_DEV_NOT_A_KEY}\n' > "$m/system/Extra props/props.txt"
touch -d '+3 min' "$m/system/Extra props/props.txt"
expect_fail "$SCRIPT" build --base "$work/port.conf" --modules "$m"
grep -q 'HYOS_DEV_NOT_A_KEY} is not set' "$work/failure.log"
printf 'ro.extra.final=2\n' > "$m/system/Extra props/props.txt"
touch -d '+4 min' "$m/system/Extra props/props.txt"
B
grep -qx 'ro.extra.final=2' "$p/fs/system/system/build.prop"
! grep -q 'ro.test.density' "$p/fs/system/system/build.prop"
echo 'OK: device.conf keys in props.txt, missing key refused, value change redoes the module'
# REQUIRES=: a module only applies to devices whose device.conf has the value (y2s: NFC_CHIP=slsi,
# AB=virtual); a malformed value is refused.
mk 'system/Needs slsi' 'PRIORITY=70' 'REQUIRES=NFC_CHIP=pn547|slsi AB=virtual'
mk 'system/Needs pn547' 'PRIORITY=71' 'REQUIRES=NFC_CHIP=pn547'
mk 'system/Needs unset' 'PRIORITY=72' 'REQUIRES=NOT_A_KEY=x'
# DONOR= is the platform's HyperOS donor (y2s: nezha).
mk 'system/Needs nezha donor' 'PRIORITY=73' 'REQUIRES=DONOR=nezha'
mk 'system/Needs mist donor' 'PRIORITY=74' 'REQUIRES=DONOR=mist'
"$SCRIPT" plan --base "$work/port.conf" --modules "$m" > "$work/plan.out" 2>&1
grep -q 'system/Needs slsi' "$work/plan.out"
! grep -q 'system/Needs pn547' "$work/plan.out"
! grep -q 'system/Needs unset' "$work/plan.out"
grep -q 'system/Needs nezha donor' "$work/plan.out"
! grep -q 'system/Needs mist donor' "$work/plan.out"
printf 'REQUIRES=NFC_CHIP\n' >> "$m/system/Needs pn547/module.conf"
expect_fail "$SCRIPT" plan --base "$work/port.conf" --modules "$m"
grep -q 'REQUIRES must be KEY=value pairs' "$work/failure.log"
rm -rf -- "$m/system/Needs slsi" "$m/system/Needs pn547" "$m/system/Needs unset" "$m/system/Needs nezha donor" "$m/system/Needs mist donor"
# PARTITIONS: a partition of the base file missing from device.conf is refused.
sed -i 's/^PARTITIONS=.*/PARTITIONS=system vendor/' "$sandbox/devices/y2s/device.conf"
expect_fail "$sandbox/scripts/port.sh" build --base "$work/port.conf" --modules "$m"
grep -q 'is not in PARTITIONS of devices/y2s/device.conf' "$work/failure.log"
echo 'OK: REQUIRES= by device.conf hardware keys and the HyperOS donor, PARTITIONS refusal'
# Build directory: cleaned when the module changes.
printf '# change\n' >> "$m/product/Uses disabled/apply.sh"
B
[[ $(wc -l < "$p/fs/product/etc/runs") == 1 ]]
grep -q 'product/Uses disabled' "$work/inc.err"
echo 'OK: module build directory cleaned and redone'
# Deleted module: what it did is undone from the base.
rm -rf "$m/system/Remove old apps"
sed -i '/^BEFORE=Remove old apps$/d' "$m/system/System props/module.conf"
B
[[ -f $p/fs/system/system/app/Old/Old.apk ]]
grep -q '^system/app/Old/Old.apk ' "$p/config/fs_config-system"
grep -q 'Old\\.apk' "$p/config/file_context-system"
echo 'OK: removed module undone from the base'
# Interruption: the next run recopies the base and reapplies everything.
touch "$p/state/incomplete"
B
grep -q 'interrupted: the base will be recopied' "$work/inc.err"
grep -q 'full copy' "$work/inc.err"
[[ ! -e $p/fs/system/loose-in-work-dir && ! -e $p/state/incomplete ]]
echo 'OK: interrupted run redone from scratch'

# --- Separate stages: base, patches and apps --------------------------------------
P() { "$SCRIPT" "$1" --base "$work/port.conf" --modules "$m" "${@:2}" > /dev/null 2> "$work/st.err" || { cat "$work/st.err" >&2; exit 1; }; }
rm -rf "$p"
expect_fail "$SCRIPT" patches --base "$work/port.conf" --modules "$m"
grep -q 'run the base stage first' "$work/failure.log"
P base
grep -q 'full copy' "$work/st.err"
P patches
grep -q 'to redo: 7' "$work/st.err"
# compile.sh: reads from the patched work_dir and delivers into HYOS_OUTPUT_DIR.
mk 'system/Built app' 'PRIORITY=70'
cat > "$m/system/Built app/compile.sh" <<'SH'
mkdir -p "$HYOS_OUTPUT_DIR/system/system/app/New"
cp "$HYOS_PORT_DIR/system/system/build.prop" "$HYOS_BUILD_DIR/input.prop"
grep -c . "$HYOS_BUILD_DIR/input.prop" > "$HYOS_OUTPUT_DIR/system/system/app/New/New.apk"
echo x >> "$HYOS_MODULE_DIR/../../compile-runs"
SH
expect_fail "$SCRIPT" apps --base "$work/port.conf" --modules "$m"
grep -q 'run the patches stage first' "$work/failure.log"
P patches
P apps
grep -q 'Apps: 1 built and installed, 0 kept' "$work/st.err"
[[ -f $p/fs/system/system/app/New/New.apk ]]
grep -qx 'signed:k1' "$p/fs/system/system/app/New/New.apk"
grep -qx 'system/app/New/New.apk 0 0 644 capabilities=0x0' "$p/config/fs_config-system"
grep -qx 'system/app/New 0 0 755 capabilities=0x0' "$p/config/fs_config-system"
P apps
grep -q 'Apps: 0 built and installed, 1 kept' "$work/st.err"
[[ $(wc -l < "$m/compile-runs") == 1 ]]
# Patches without changes keep the app and its fs_config entry.
P patches
grep -q 'to redo: 0' "$work/st.err"
grep -q '^system/app/New/New.apk ' "$p/config/fs_config-system"
# App module changed: patches redoes it (app uninstalled), apps rebuilds it.
printf '# change\n' >> "$m/system/Built app/compile.sh"
P patches
[[ ! -e $p/fs/system/system/app/New ]]
P apps
[[ -f $p/fs/system/system/app/New/New.apk && $(wc -l < "$m/compile-runs") == 2 ]]
rm -f "$m/compile-runs"
echo 'OK: separate base, patches and apps stages, incremental compile.sh and recorded install'
"$SCRIPT" build --base "$work/port.conf" --modules "$m" --force > /dev/null 2>&1
"$SCRIPT" plan --base "$work/port.conf" --modules "$m" --only 'system/Own context' 2> "$work/only.err" > /dev/null
[[ $(grep -cE '^  [0-9]+\.' "$work/only.err") == 2 ]]
"$SCRIPT" plan --base "$work/port.conf" --modules "$m" --device y2slte > /dev/null 2> "$work/lte.err"
grep -q 'LTE only' "$work/lte.err"
echo 'OK: --force, --only with dependencies and device filter'
# LTE assembles the same base (shared LineageOS y2s vendor).
"$SCRIPT" base --base "$work/port.conf" --modules "$m" --device y2slte > /dev/null 2>&1
[[ $(sha256sum < "$s/fs/vendor/build.prop") == $(sha256sum < "$HYOS_OUT_DIR/port/y2slte/fs/vendor/build.prop") ]]
echo 'OK: LTE base assembled with the shared LineageOS y2s vendor'

# Signing in the partitions: APK from files/ (product), created by apply.sh in another
# partition (vendor) and SIGN=false; changing the key re-signs.
mk 'product/Prebuilt app' 'PRIORITY=40'
mkdir -p "$m/product/Prebuilt app/files/app/Prebuilt"
printf 'apk\n' > "$m/product/Prebuilt app/files/app/Prebuilt/Prebuilt.apk"
printf 'text\n' > "$m/product/Prebuilt app/files/app/Prebuilt/README.txt"
mkdir -p "$m/product/Prebuilt app/files/framework"
printf 'jar\n' > "$m/product/Prebuilt app/files/framework/extra.jar"
mk 'product/Unsigned' 'PRIORITY=41' 'SIGN=false'
mkdir -p "$m/product/Unsigned/files/app/Original"
printf 'apk\n' > "$m/product/Unsigned/files/app/Original/Original.apk"
mk 'product/Creates in vendor' 'PRIORITY=42'
printf 'mkdir -p "$HYOS_PORT_DIR/vendor/app/V"; echo apk > "$HYOS_PORT_DIR/vendor/app/V/V.apk"\n' > "$m/product/Creates in vendor/apply.sh"
P patches
grep -qx 'signed:k1' "$p/fs/product/framework/extra.jar"
grep -qx 'signed:k1' "$p/fs/product/app/Prebuilt/Prebuilt.apk"
! grep -q signed "$p/fs/product/app/Prebuilt/README.txt" "$m/product/Prebuilt app/files/app/Prebuilt/Prebuilt.apk"
! grep -q signed "$p/fs/product/app/Original/Original.apk"
grep -qx 'signed:k1' "$p/fs/vendor/app/V/V.apk"
grep -q '^signed product/app/Prebuilt/Prebuilt.apk' "$p/state/mod/"*/manifest
TEST_KEY=k2 P patches
grep -qx 'signed:k2' "$p/fs/product/app/Prebuilt/Prebuilt.apk"
! grep -q 'signed:k1' "$p/fs/product/app/Prebuilt/Prebuilt.apk" "$p/fs/vendor/app/V/V.apk"
! grep -q signed "$p/fs/product/app/Original/Original.apk"
TEST_KEY=k2 P apps
grep -qx 'signed:k2' "$p/fs/system/system/app/New/New.apk"
rm -rf "$m/product/Prebuilt app" "$m/product/Unsigned" "$m/product/Creates in vendor"
P patches
[[ ! -e $p/fs/product/app/Prebuilt && ! -e $p/fs/vendor/app/V ]]
echo 'OK: APK and JAR signing in any partition (files/, apply.sh, compile.sh), SIGN=false and key change'

mk 'system/Cycle A' 'AFTER=Cycle B'
mk 'system/Cycle B' 'AFTER=Cycle A'
expect_fail "$SCRIPT" plan --base "$work/port.conf" --modules "$m"
grep -q 'Circular dependency between: "system/Cycle A" "system/Cycle B"' "$work/failure.log"
rm -rf "$m/system/Cycle A" "$m/system/Cycle B"
mk 'system/Broken' 'AFTER=vendor/Does not exist'
expect_fail "$SCRIPT" plan --base "$work/port.conf" --modules "$m"
grep -q 'AFTER "vendor/Does not exist" does not exist' "$work/failure.log"
rm -rf "$m/system/Broken"
mk 'system/Wrong key' 'PRIO=1'
expect_fail "$SCRIPT" plan --base "$work/port.conf" --modules "$m"
grep -q 'unknown key: PRIO' "$work/failure.log"
rm -rf "$m/system/Wrong key"
# A missing --base file is refused with a message, before anything reads it.
expect_fail "$SCRIPT" plan --base "$work/missing.conf" --modules "$m"
grep -q "Error: Base not found: $work/missing.conf" "$work/failure.log"
# A failed module script shows the end of its log on the terminal.
mk 'system/Fails' 'PRIORITY=1'
printf 'echo fail-detail-line\nexit 3\n' > "$m/system/Fails/apply.sh"
expect_fail "$SCRIPT" build --base "$work/port.conf" --modules "$m"
grep -q 'apply.sh of system/Fails failed (exit 3)' "$work/failure.log"
grep -qx '    fail-detail-line' "$work/failure.log"
grep -q 'Error: apply.sh of "system/Fails" failed.' "$work/failure.log"
rm -rf "$m/system/Fails"
mkdir -p "$m/system/File with space/files/system"
printf 'x\n' > "$m/system/File with space/files/system/a b.txt"
expect_fail "$SCRIPT" build --base "$work/port.conf" --modules "$m" --force
grep -q 'Paths with spaces are not supported' "$work/failure.log"
echo 'OK: cycle, missing dependency, invalid key and file with space rejected'

# Real ABI modules: keep the ARM32 binaries and the metadata in both variants.
mkdir -p "$s/fs/odm/etc" "$s/fs/vendor/lib" "$work/abi/vendor" "$work/abi/odm" "$work/abi/system"
printf 'system=hyperos\nvendor=lineage\nodm=lineage\n' > "$work/abi.conf"
printf 'ro.debuggable=0\nro.adb.secure=1\nro.secure=1\n' >> "$h/fs/system/system/build.prop"
printf 'ro.vendor.product.cpu.abilist=arm64-v8a,armeabi-v7a\nro.vendor.product.cpu.abilist32=armeabi-v7a\n' > "$s/fs/vendor/build.prop"
printf 'ro.zygote=zygote64_32\ndalvik.vm.isa.arm.variant=cortex-a15\ndalvik.vm.isa.arm.features=default\n' > "$s/fs/vendor/default.prop"
printf 'ro.odm.product.cpu.abilist=arm64-v8a,armeabi-v7a\nro.odm.product.cpu.abilist32=armeabi-v7a\n' > "$s/fs/odm/etc/build.prop"
printf 'preserved ARM32 binary\n' > "$s/fs/vendor/lib/driver32.so"
printf 'odm 0 0 755 capabilities=0x0\nodm/etc 0 0 755 capabilities=0x0\n' > "$s/config/fs_config-odm"
printf '/odm u:object_r:vendor_file:s0\n' > "$s/config/file_context-odm"
cp -a "$ROOT/port/vendor/64-bit only ABI" "$work/abi/vendor/"
cp -a "$ROOT/port/odm/64-bit only ABI" "$work/abi/odm/"
cp -a "$ROOT/port/system/Temporary debugging" "$work/abi/system/"
# The module is disabled in the project since 29/11/2026 (authenticated ADB for the beta); the test
# enables its copy to keep checking it.
sed -i 's/^ENABLED=false$/ENABLED=true/' "$work/abi/system/Temporary debugging/module.conf"
for target in y2s y2slte; do
    "$SCRIPT" base --base "$work/abi.conf" --modules "$work/abi" --device "$target" --force > /dev/null 2> "$work/abi.log" || { cat "$work/abi.log" >&2; exit 1; }
    for round in 1 2; do
        "$SCRIPT" patches --base "$work/abi.conf" --modules "$work/abi" --device "$target" > /dev/null 2> "$work/abi.log" || { cat "$work/abi.log" >&2; exit 1; }
        dest="$HYOS_OUT_DIR/port/$target"
        grep -qx 'ro.debuggable=0' "$dest/fs/system/system/build.prop"
        grep -qx 'ro.adb.secure=0' "$dest/fs/system/system/build.prop"
        grep -qx 'ro.secure=1' "$dest/fs/system/system/build.prop"
        [[ ! -e $dest/fs/system/vendor/default.prop ]]
        grep -qx 'ro.vendor.product.cpu.abilist=arm64-v8a' "$dest/fs/vendor/build.prop"
        grep -qx 'ro.vendor.product.cpu.abilist32=' "$dest/fs/vendor/build.prop"
        grep -qx 'ro.odm.product.cpu.abilist32=' "$dest/fs/odm/etc/build.prop"
        grep -qx 'ro.odm.product.cpu.abilist=arm64-v8a' "$dest/fs/odm/etc/build.prop"
        grep -qx 'dalvik.vm.dex2oat64.enabled=true' "$dest/fs/vendor/build.prop"
        grep -qx 'ro.zygote=zygote64' "$dest/fs/vendor/build.prop" "$dest/fs/vendor/default.prop"
        grep -qx 'dalvik.vm.isa.arm.variant=cortex-a15' "$dest/fs/vendor/default.prop"
        grep -qx 'dalvik.vm.isa.arm.features=default' "$dest/fs/vendor/default.prop"
        [[ $(sha256sum < "$s/fs/vendor/lib/driver32.so") == $(sha256sum < "$dest/fs/vendor/lib/driver32.so") ]]
        diff "$s/config/file_context-odm" "$dest/config/file_context-odm"
    done
done
grep -qx 'ro.zygote=zygote64_32' "$s/fs/vendor/default.prop"
echo 'OK: real ABI64 modules, resume, intact sources and ARM32 libraries preserved on y2s/y2slte'

grep -qx 'ro.debuggable=0' "$h/fs/system/system/build.prop"
echo 'OK: real temporary debugging module on both targets, with reapplication and preserved source'
echo 'All port tests passed.'
