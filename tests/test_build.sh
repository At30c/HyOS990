#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# build.sh tests with mocked dependencies, downloader, extractor and stage scripts: no network,
# apt, download, extraction or build. Since 29/11/2026 the build only knows the HyperOS donor and
# the LineageOS 24.0 vendor base (the Samsung firmware is no longer used).
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/scripts" "$work/configs"
cp -- "$ROOT/build.sh" "$work/build.sh"
cp -- "$ROOT/scripts/logging.sh" "$work/scripts/"
cp -- "$ROOT/scripts/device.sh" "$work/scripts/"
cp -- "$ROOT/scripts/wsl_check.sh" "$work/scripts/"
cp -r -- "$ROOT/devices" "$ROOT/platforms" "$work/"
export HYOS_OUT_DIR="$work/artifacts"
export TEST_BUILD_LOG="$work/calls.log"
cat > "$work/scripts/downloader.sh" <<'MOCK'
#!/usr/bin/env bash
printf '%s\n' "$*" >> "$TEST_BUILD_LOG"
[[ ${TEST_FAIL_ON:-} != "$1 $2" ]]
MOCK
cat > "$work/scripts/extractor.sh" <<'MOCK'
#!/usr/bin/env bash
printf 'extract: %s\n' "$*" >> "$TEST_BUILD_LOG"
[[ ${TEST_FAIL_ON:-} != "extract $1 $2" ]]
MOCK
# build.sh reads the pinned LineageOS vendor version from the catalog.
cat > "$work/scripts/dependencies.sh" <<'MOCK'
#!/usr/bin/env bash
# HYOS_LINEAGE_VENDOR_VERSION=lineage-test
if [[ $1 == check-build ]]; then
    [[ ${TEST_FAIL_ON:-} != 'deps check-build' ]]
    exit $?
fi
printf 'deps: %s\n' "$*" >> "$TEST_BUILD_LOG"
[[ ${TEST_FAIL_ON:-} != "deps $1" ]]
MOCK
sed -i 's/^# HYOS_LINEAGE_VENDOR_VERSION=/HYOS_LINEAGE_VENDOR_VERSION=/' "$work/scripts/dependencies.sh"
for s in port images package lineage_vendor lineage_kernel; do
    printf '#!/usr/bin/env bash\nprintf "%s: %%s\\n" "$*" >> "$TEST_BUILD_LOG"\n[[ ${TEST_FAIL_ON:-} != "%s $1" ]]\n' "$s" "$s" > "$work/scripts/$s.sh"
done
chmod +x "$work/scripts/"*.sh
printf 'DEVICE=nezha\nREGION=CNXM\nMETHOD=Fastboot\n' > "$work/configs/hyperos.conf"
BUILD="$work/build.sh"
D="$work/scripts/downloader.sh"
H="--config $work/configs/hyperos.conf"
A=$HYOS_OUT_DIR
# Arguments build.sh adds for the LineageOS base, per device.
vb_port() { printf -- '--base %s --output %s' "$work/scripts/port.conf" "$A/port/$1-lineage"; }
vb_images() { printf -- '--base %s --port %s --output %s' "$work/scripts/port.conf" "$A/port/$1-lineage" "$A/images/$1-lineage"; }
vb_package() { printf -- '--port %s --images %s --kernel %s --output %s --boot-base %s' "$A/port/$1-lineage" \
    "$A/images/$1-lineage" "$A/kernel/out-lineage/$1" "$A/package/$1-lineage" \
    "$A/extract/lineage/y2s/lineage-test/stock/boot.img"; }
reset() { : > "$TEST_BUILD_LOG"; }
expect_fail() {
    if "$@" > "$work/failure.log" 2>&1; then
        echo "FAILED: command should have failed: $*" >&2
        exit 1
    fi
}

[[ $("$BUILD" --list) == $'deps\ndownload\nextract\nkernel\nbase\npatches\napps\nimages\npackage' ]]
"$BUILD" --help | grep -q 'Available stages: deps, download, extract, kernel, base, patches, apps, images, package'
! "$BUILD" --help | grep -qi 'samsung-config\|--vendor-base\|--kernel-source'
echo 'OK: help and stage listing'

reset
expect_fail env TEST_FAIL_ON='deps check-build' "$BUILD" kernel
[[ ! -s $TEST_BUILD_LOG ]]
echo 'OK: a preflight failure stops before building'

reset
expect_fail "$BUILD"
grep -q 'HyperOS version not selected' "$work/failure.log"
[[ ! -s $TEST_BUILD_LOG ]]
echo 'OK: requires the HyperOS version before any call'

reset
"$BUILD" --hyperos-latest --output "$work/out"
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' \
    "deps: install all" \
    "hyperos check-deps $H" \
    "hyperos download $H --latest --output $work/out" \
    "extract: hyperos check-deps" \
    "extract: hyperos extract $H --downloads $work/out" \
    "lineage_vendor: y2s" \
    "lineage_kernel: y2s" \
    "port: base $(vb_port y2s)" "port: patches $(vb_port y2s)" "port: apps $(vb_port y2s)" \
    "images: check-deps" "images: build $(vb_images y2s)" \
    "package: check-deps" "package: build $(vb_package y2s)")
echo 'OK: all stages in order, HyperOS donor and LineageOS base'

reset
"$BUILD" kernel base patches apps --device y2slte --repack --module 'system/Module with space'
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "lineage_kernel: y2slte" \
    "port: base --device y2slte $(vb_port y2slte) --force" \
    "port: patches --device y2slte $(vb_port y2slte) --redo system/Module with space" \
    "port: apps --device y2slte $(vb_port y2slte) --redo system/Module with space")
# Only the device being built keeps its port work_dir (02/01/2027); HYOS_KEEP_PORTS=1 keeps them all.
mkdir -p "$A/port/f41-lineage/state" "$A/port/y2slte-lineage/state" "$A/port/loose"
reset
"$BUILD" base --device y2slte > "$work/prune.log" 2>&1
[[ ! -e $A/port/f41-lineage && -d $A/port/y2slte-lineage/state && -d $A/port/loose ]]
grep -q 'Removing the port of f41-lineage' "$work/prune.log"
mkdir -p "$A/port/f41-lineage/state"
"$BUILD" base --device y2slte --dry-run > "$work/prune.log" 2>&1
[[ -d $A/port/f41-lineage/state ]] && grep -q "\[dry-run\] rm -rf -- $A/port/f41-lineage" "$work/prune.log"
HYOS_KEEP_PORTS=1 "$BUILD" base --device y2slte > /dev/null 2>&1
[[ -d $A/port/f41-lineage/state ]]
rm -rf "$A/port/f41-lineage" "$A/port/loose"
reset
"$BUILD" --from patches --to images --fast > "$work/range.log" 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "port: patches $(vb_port y2s)" "port: apps $(vb_port y2s)" \
    "images: check-deps" "images: build $(vb_images y2s) --fast")
reset
"$BUILD" package --device y2slte --no-kernel --format odin --fast --userdata-size auto > /dev/null 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "package: check-deps" \
    "package: build --device y2slte $(vb_package y2slte) --fast --no-kernel --format odin --userdata-size auto")
reset
"$BUILD" --from apps > /dev/null 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "port: apps $(vb_port y2s)" "images: check-deps" "images: build $(vb_images y2s)" \
    "package: check-deps" "package: build $(vb_package y2s)")
expect_fail "$BUILD" apps --from base
expect_fail "$BUILD" --from image
expect_fail "$BUILD" --from apps --to base
reset
"$BUILD" base --dry-run > /dev/null 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "port: plan $(vb_port y2s)")
expect_fail env TEST_FAIL_ON='lineage_kernel y2s' "$BUILD" kernel base
! grep -q '^port:' "$TEST_BUILD_LOG"
echo 'OK: kernel, base, patches and apps stages with options, ranges, module, dry run and stop on failure'

reset
"$BUILD" download --dry-run --hyperos-version OS2.0.1.0.TESTCNXM > "$work/dry.log" 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "hyperos check-deps $H")
grep -q "\[dry-run\] $D hyperos download --config $work/configs/hyperos.conf --version OS2.0.1.0.TESTCNXM" "$work/dry.log"
grep -q 'nothing was installed, downloaded or extracted' "$work/dry.log"
echo 'OK: dry run validates without downloading'

reset
printf 'VERSION=latest\n' >> "$work/configs/hyperos.conf"
"$BUILD" download
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "hyperos check-deps $H" "hyperos download $H")
echo 'OK: VERSION in the configuration'

reset
expect_fail env TEST_FAIL_ON='hyperos check-deps' "$BUILD"
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "deps: install all" "hyperos check-deps $H")
reset
expect_fail env TEST_FAIL_ON='deps install' "$BUILD"
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "deps: install all")
reset
expect_fail env TEST_FAIL_ON='hyperos download' "$BUILD"
! grep -q 'extract:' "$TEST_BUILD_LOG"
reset
expect_fail env TEST_FAIL_ON='extract hyperos extract' "$BUILD" extract
! grep -q 'lineage_vendor:' "$TEST_BUILD_LOG"
echo 'OK: failures stop the build'

# Standalone extract stage: does not require the HyperOS version and passes the extraction options.
reset
"$BUILD" extract --keep-intermediate --reextract
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "extract: hyperos check-deps" \
    "extract: hyperos extract $H --keep-intermediate --force" "lineage_vendor: y2s --reextract")
reset
"$BUILD" extract --dry-run > "$work/dry-extract.log" 2>&1
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "extract: hyperos check-deps")
grep -q "\[dry-run\] $work/scripts/extractor.sh hyperos extract" "$work/dry-extract.log"
grep -q "\[dry-run\] bash $work/scripts/lineage_vendor.sh" "$work/dry-extract.log"
# Stages typed out of order run in the official order.
reset
"$BUILD" extract download
[[ $(head -n 1 "$TEST_BUILD_LOG") == "hyperos check-deps $H" && $(tail -n 1 "$TEST_BUILD_LOG") == "lineage_vendor: y2s" ]]
echo 'OK: extract stage, passed options and official order'

# deps stage: installs in a real run and only plans in a dry run.
reset
"$BUILD" deps
diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' "deps: install all")
reset
"$BUILD" --dry-run > /dev/null 2>&1
[[ $(head -n 1 "$TEST_BUILD_LOG") == 'deps: plan all' ]]
! grep -q 'deps: install' "$TEST_BUILD_LOG"
echo 'OK: deps stage, real install and plan in dry run'

expect_fail "$BUILD" compile
expect_fail "$BUILD" download download
expect_fail "$BUILD" extract extract
expect_fail "$BUILD" --hyperos-latest --hyperos-version OS1
expect_fail "$BUILD" --output
expect_fail "$BUILD" --unknown
for removed in '--source samsung' '--samsung-latest' '--vendor-base samsung' '--kernel-source /k' '--threads 2'; do
    read -r -a options <<< "$removed"
    expect_fail "$BUILD" "${options[@]}"
done
echo 'OK: option validation (Samsung options removed)'

# Global selection by shortcut and by option: every build stage receives the target.
for target in y2s y2slte; do
    reset
    "$BUILD" "$target" --from kernel > "$work/target.log" 2>&1
    diff <(cat "$TEST_BUILD_LOG") <(printf '%s\n' \
        "lineage_kernel: $target" \
        "port: base --device $target $(vb_port "$target")" "port: patches --device $target $(vb_port "$target")" \
        "port: apps --device $target $(vb_port "$target")" \
        'images: check-deps' "images: build $(vb_images "$target") --device $target" \
        'package: check-deps' "package: build --device $target $(vb_package "$target")")
    grep -q "Selected device: $target" "$work/target.log"
    reset
    "$BUILD" --device "$target" --from kernel > /dev/null 2>&1
    grep -qx "package: build --device $target $(vb_package "$target")" "$TEST_BUILD_LOG"
done
for args in '--device unknown' 'y2s --device y2slte' 'y2slte y2s'; do
    reset
    # Words controlled by the test itself, no external input.
    read -r -a options <<< "$args"
    expect_fail "$BUILD" "${options[@]}"
    [[ ! -s $TEST_BUILD_LOG ]]
done
echo 'OK: selection of both devices and early rejection of invalid/conflicting targets'
echo 'All build tests passed.'
