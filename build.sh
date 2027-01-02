#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: builder entry point. Runs the stages in order, one at a time,
# delegating the work to the scripts in scripts/. Implemented stages: deps, download,
# extract, kernel, base, patches, apps, images and package.
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
source "$ROOT/scripts/logging.sh"
source "$ROOT/scripts/device.sh"
if [[ ${HYOS_LOG_WRAPPED:-} != "$ROOT/build.sh" ]]; then
    if hyos_log_run "$ROOT/build.sh" build "$@"; then exit 0; else exit $?; fi
fi
DEPENDENCIES="$ROOT/scripts/dependencies.sh"
DOWNLOADER="$ROOT/scripts/downloader.sh"
EXTRACTOR="$ROOT/scripts/extractor.sh"
PORT="$ROOT/scripts/port.sh"
IMAGES="$ROOT/scripts/images.sh"
PACKAGE="$ROOT/scripts/package.sh"
# Official stage order. New stages go here and get a stage_<name> function.
STAGES=(deps download extract kernel base patches apps images package)
trap 'echo "Build interrupted. Run the same command to resume." >&2; exit 130' INT
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
# Windows (WSL2, since 06/12/2026): refuse what breaks the build (WSL1, repository or out/ on a
# Windows drive, CRLF checkout) before any stage; outside WSL the check does nothing.
if grep -qi microsoft /proc/sys/kernel/osrelease 2>/dev/null; then
    bash "$ROOT/scripts/wsl_check.sh" --quiet || fail 'WSL environment not ready (bash scripts/wsl_check.sh, docs/windows-wsl2.md).'
fi

help() {
    cat <<'TXT'
Usage: ./build.sh [STAGE...] [options]
       ./build.sh <device> [STAGE...] [options]
       ./build.sh --list
       ./build.sh --list-devices

Runs the stages in the official order, one at a time. Without STAGE, runs all of them.
Available stages: deps, download, extract, kernel, base, patches, apps, images, package
To run only part of it: name the stages (e.g. ./build.sh apps), a range
(--from STAGE, --to STAGE) or a module (--module "partition/name", in patches and apps).

The build uses the HyperOS donor, the LineageOS 24.0 vendor of the device and the LineageOS kernel with
the HyOS990 series; the Samsung firmware is no longer used (29/11/2026). A few fixed Samsung
inputs live in configs/avb and configs/samsung-stock.

Stage deps (scripts/dependencies.sh install): installs whatever is missing, preferring
apt (may ask for the sudo password); yq comes from a pinned download and lpunpack/lpmake
are built from the pinned android-tools. If nothing is missing, nothing changes.

Stage download (scripts/downloader.sh): the HyperOS donor.
  --hyperos-config FILE    Default: HYPEROS_CONFIG of the platform, or configs/hyperos.conf; another
                           file must name the same donor (DEVICE and REGION)
  --hyperos-version VER    Pin the HyperOS version OS… (overrides the configuration)
  --hyperos-latest         Select the latest HyperOS version
  --output DIRECTORY       Downloads base directory (default: out/downloads/)

Stage extract: the HyperOS package (scripts/extractor.sh, with a progress bar) and the pinned
LineageOS 24.0 vendor of the device (scripts/lineage_vendor.sh, downloaded when missing).
  --keep-intermediate      Keep the intermediate files after each step
  --reextract              Delete the existing extraction and redo it
  Packages are looked up in the downloads base directory (--output, if given).
  Result in out/extract/hyperos/<device>/<version>/ and out/extract/lineage/<vendor codename>/<version>/.

Stage kernel (scripts/lineage_kernel.sh): the LineageOS kernel with the HyOS990 series (also the
lineage branch of At30c/HyOS990-kernel), Android Clang 14 r450784d; Image, DTB image and DTBO in
out/kernel/out-lineage/<device>/. Incremental.

Port stages (scripts/port.sh, work_dir out/port/<device>-lineage/ reused; see port/README.md):
  base      copies the base of each partition (scripts/port.conf); only recopies the
            partition whose extraction changed.
  patches   applies the modules in port/<partition>/<module>/ by priority and
            dependencies; only the modules whose directory changed (fast SHA-256) are
            undone from the base and reapplied.
  apps      builds the APK/JAR (modules' compile.sh) that changed and installs the result.
  images    produces out/images/<device>-lineage/: an unchanged partition reuses the original
            image; a changed partition becomes EROFS (LZ4, fs_config and SELinux).
  package   recovery zip (AOSP updater), AP_*.tar.md5 (Odin) and kernel-only zip, in
            out/package/<device>-lineage/.
  --fast                   images/package: fast compression (tests)
  --no-kernel              package: no boot/dtbo (only to test the chain)
  --format FORMAT          package: all (default), odin (TWRP), odin-direct, zip or kernel
  --userdata-size N        package: auto (default, from the ZIP) or size in bytes
  --avb-flags N            package: vbmeta flags (3 = disabled, default; 0 = experimental signed)
  --repack                 Delete the work_dir and recopy the base (base stage, --force)
  --module REF             In patches: force redoing the module; in apps: force building it
                           (modules with a missing or stale apps result are built too).
                           REF is "partition/name"; repeatable

Stage range:
  --from STAGE             Start at this stage (inclusive)
  --to STAGE               Stop at this stage (inclusive)

General:
  --device DEVICE          a device of devices/ (devices/<device>/device.conf; default y2s).
                           Applies to kernel, base, patches, apps, images and package.
                           The shortcut ./build.sh <device> is also accepted.
  --list-devices           List the devices (codename, model, platform, name, maintainer); a
                           device.conf or platform.conf with an error is reported
  --dry-run                Validate and show the commands without installing, downloading or extracting
  --list                   List the stages in execution order
  --help, -h               Show this help

The HyperOS version is not chosen automatically: pass --hyperos-version,
--hyperos-latest or set VERSION in the HyperOS configuration.

Examples:
  ./build.sh y2slte --from base --to package --format zip
  ./build.sh kernel --device y2slte
  y2s and y2slte share the vendor and modules; each has its own kernel Image and DTBO.
  ./build.sh download --dry-run --hyperos-latest
  ./build.sh extract
TXT
}

stages=() output='' dry_run=false keep_intermediate=false reextract=false
device='' port_force=false
select_device() {
    hyos_device_valid "$1" || fail "Invalid device: $1. Available: $(hyos_devices | tr '\n' ' ')"
    [[ -z $device || $device == "$1" ]] || fail 'Conflicting device selections; use one device per run.'
    device=$1
}
pkg_fast=false pkg_no_kernel=false pkg_format='' pkg_avb_flags='' pkg_userdata_size=''
modules=() from_stage='' to_stage=''
hyperos_config='' hyperos_version='' hyperos_latest=false
while [[ $# -gt 0 ]]; do
    option=$1
    shift
    case $option in
        --help|-h) help; exit 0 ;;
        --list) printf '%s\n' "${STAGES[@]}"; exit 0 ;;
        --list-devices)
            for d in $(hyos_devices); do
                ( hyos_load_device "$d" >/dev/null && printf '%-10s %-8s %-12s %-18s %s\n' "$d" "$HYOS_DEV_MODEL" "$HYOS_DEV_PLATFORM" "$HYOS_DEV_NAME" "$HYOS_DEV_MAINTAINER" )
            done
            exit 0 ;;
        --dry-run) dry_run=true; continue ;;
        --hyperos-latest) hyperos_latest=true; continue ;;
        --keep-intermediate) keep_intermediate=true; continue ;;
        --reextract) reextract=true; continue ;;
        --repack) port_force=true; continue ;;
        --fast) pkg_fast=true; continue ;;
        --no-kernel) pkg_no_kernel=true; continue ;;
        --*) ;;
        *) if hyos_device_valid "$option"; then select_device "$option"; continue; fi ;;
    esac
    case $option in
        --hyperos-config|--hyperos-version|--output) ;;
        --device|--module|--from|--to|--format|--avb-flags|--userdata-size) ;;
        --*) fail "Unknown option: $option" ;;
        *)
            [[ " ${STAGES[*]} " == *" $option "* ]] || fail "Unknown stage: $option. Use --list."
            [[ " ${stages[*]} " != *" $option "* ]] || fail "Repeated stage: $option"
            stages+=("$option")
            continue ;;
    esac
    [[ $# -gt 0 && -n $1 && $1 != --* ]] || fail "Provide a value for $option."
    case $option in
        --hyperos-config) hyperos_config=$1 ;;
        --hyperos-version) hyperos_version=$1 ;;
        --output) output=$1 ;;
        --device) select_device "$1" ;;
        --module) modules+=("$1") ;;
        --from) from_stage=$1 ;;
        --to) to_stage=$1 ;;
        --format) pkg_format=$1 ;;
        --avb-flags) pkg_avb_flags=$1 ;;
        --userdata-size) pkg_userdata_size=$1 ;;
    esac
    shift
done
for bound in "$from_stage" "$to_stage"; do
    [[ -z $bound || " ${STAGES[*]} " == *" $bound "* ]] || fail "Unknown stage in --from/--to: $bound. Use --list."
done
if [[ -n $from_stage || -n $to_stage ]]; then
    (( ${#stages[@]} == 0 )) || fail 'Use explicit stages or --from/--to, not both.'
    inside=false
    [[ -n $from_stage ]] || inside=true
    for stage in "${STAGES[@]}"; do
        [[ $stage != "$from_stage" ]] || inside=true
        $inside && stages+=("$stage")
        [[ $stage != "$to_stage" ]] || break
    done
    (( ${#stages[@]} )) || fail "Empty range: --from $from_stage --to $to_stage."
elif [[ ${#stages[@]} -eq 0 ]]; then
    stages=("${STAGES[@]}")
else
    # Always run in the official order, regardless of the order typed.
    requested=" ${stages[*]} " stages=()
    for stage in "${STAGES[@]}"; do [[ $requested != *" $stage "* ]] || stages+=("$stage"); done
fi
[[ -z $hyperos_version || $hyperos_latest == false ]] || fail '--hyperos-version and --hyperos-latest are mutually exclusive.'
[[ -x $DOWNLOADER ]] || fail "Downloader not found or not executable: $DOWNLOADER"

run() {
    if [[ $dry_run == true ]]; then
        printf '[dry-run]'; printf ' %q' "$@"; printf '\n'
    else
        "$@"
    fi
}

# Local download selection, checked before any stage (deps included), so that nothing is
# installed if the build is going to fail for lack of a user choice.
preflight_download() {
    [[ -f $hyperos_config && -r $hyperos_config ]] || fail "hyperos configuration not found or unreadable: $hyperos_config"
    if [[ -z $hyperos_version && $hyperos_latest == false ]] && ! grep -q '^VERSION=' "$hyperos_config"; then
        fail "HyperOS version not selected. Use --hyperos-version, --hyperos-latest or VERSION in $hyperos_config."
    fi
}

stage_deps() {
    [[ -x $DEPENDENCIES ]] || fail "Dependency catalog not found: $DEPENDENCIES"
    if [[ $dry_run == true ]]; then
        # Dry run: only shows what would be installed, without apt or sudo.
        "$DEPENDENCIES" plan all
    else
        "$DEPENDENCIES" install all
    fi
}

stage_download() {
    local commands=()
    # check-deps also validates the configuration contents, without network access.
    info "Validating firmware selection: hyperos"
    "$DOWNLOADER" hyperos check-deps --config "$hyperos_config"
    commands=("$DOWNLOADER" hyperos download --config "$hyperos_config")
    [[ -z $hyperos_version ]] || commands+=(--version "$hyperos_version")
    [[ $hyperos_latest == false ]] || commands+=(--latest)
    [[ -z $output ]] || commands+=(--output "$output")
    info "--> Download hyperos"
    run "${commands[@]}"
}

# LineageOS 24.0 vendor base (docs/lineage-base.md), the only one since 29/11/2026: own work_dir,
# images and packages under <device>-lineage.
vb_out=${HYOS_OUT_DIR:-"$ROOT/out"} vb_dev=${device:-y2s}
# Device and platform (devices/<device>/device.conf, platforms/<platform>/platform.conf).
hyos_load_device "$vb_dev" || fail "device $vb_dev could not be loaded."
# HyperOS donor of the platform (HYPEROS_CONFIG). The later stages look for that donor, so another
# configuration file may change the version or the channel, not the donor.
if [[ -z $hyperos_config ]]; then
    hyperos_config="$ROOT/$HYOS_PLAT_HYPEROS_CONFIG"
elif [[ -f $hyperos_config ]]; then
    for k in DEVICE REGION; do
        v=$(sed -n "s/^[[:space:]]*$k=[[:space:]]*\([^[:space:]]*\).*/\1/p" "$hyperos_config" | tail -1)
        [[ $v == "$(hyos_donor_value "$k")" ]] || fail "$hyperos_config: $k=$v is not the donor of platform $HYOS_DEV_PLATFORM ($HYOS_PLAT_HYPEROS_CONFIG)."
    done
fi
vb_ver=$(sed -n "s/^${HYOS_DEV_VENDOR_CATALOG}_VERSION=//p" "$ROOT/scripts/dependencies.sh")
[[ -n $vb_ver ]] || fail "${HYOS_DEV_VENDOR_CATALOG}_VERSION missing from scripts/dependencies.sh."
vb_vendor="$vb_out/extract/lineage/$HYOS_DEV_VENDOR_CODENAME/$vb_ver"
VB_PORT=(--base "$ROOT/$HYOS_PLAT_PORT_CONFIG" --output "$vb_out/port/$vb_dev-lineage")
VB_IMAGES=(--base "$ROOT/$HYOS_PLAT_PORT_CONFIG" --port "$vb_out/port/$vb_dev-lineage"
    --output "$vb_out/images/$vb_dev-lineage")
# Boot header and ramdisk from the official LineageOS boot.img (its first-stage init matches
# the vendor); Image, DTB and DTBO from scripts/lineage_kernel.sh.
VB_PACKAGE=(--port "$vb_out/port/$vb_dev-lineage" --images "$vb_out/images/$vb_dev-lineage"
    --kernel "$vb_out/kernel/out-lineage/$vb_dev" --output "$vb_out/package/$vb_dev-lineage"
    --boot-base "$vb_vendor/stock/boot.img")

stage_extract() {
    local commands=()
    [[ -x $EXTRACTOR ]] || fail "Extractor not found or not executable: $EXTRACTOR"
    "$EXTRACTOR" hyperos check-deps
    commands=("$EXTRACTOR" hyperos extract --config "$hyperos_config")
    [[ -z $hyperos_version ]] || commands+=(--version "$hyperos_version")
    [[ -z $output ]] || commands+=(--downloads "$output")
    [[ $keep_intermediate == false ]] || commands+=(--keep-intermediate)
    [[ $reextract == false ]] || commands+=(--force)
    info "--> Extraction hyperos"
    run "${commands[@]}"
    commands=(bash "$ROOT/scripts/lineage_vendor.sh" "$vb_dev")
    [[ $reextract == false ]] || commands+=(--reextract)
    info "--> Extraction of the LineageOS 24.0 vendor"
    run "${commands[@]}"
}

stage_kernel() {
    info "--> LineageOS 24.0 kernel with the HyOS990 series ($HYOS_PLAT_KERNEL_SCRIPT)"
    run bash "$ROOT/$HYOS_PLAT_KERNEL_SCRIPT" ${HYOS_PLAT_KERNEL_ACTION:-} "$vb_dev"
}

port_args() { # arguments shared by the port stages
    PORT_ARGS=()
    [[ -z $device ]] || PORT_ARGS+=(--device "$device")
    PORT_ARGS+=("${VB_PORT[@]}")
}
port_stage() { # port_stage SUBSTAGE
    local commands=("$PORT" "$1") ref
    [[ -x $PORT ]] || fail "Port assembler not found or not executable: $PORT"
    port_args
    commands+=("${PORT_ARGS[@]}")
    [[ $1 != base || $port_force == false ]] || commands+=(--force)
    if [[ $1 != base ]]; then for ref in "${modules[@]}"; do commands+=(--redo "$ref"); done; fi
    if [[ $dry_run == true ]]; then
        # Dry run: shows the module order (once) and the command.
        [[ $1 != base ]] || "$PORT" plan "${PORT_ARGS[@]}"
        run "${commands[@]}"
        return
    fi
    info "--> Port: $1"
    run "${commands[@]}"
}
# Only the device being built keeps its port work_dir (02/01/2027, owner's decision): the base stage
# of one device removes out/port/<other>-lineage (7 to 14 GB each). Images, packages, kernel objects
# and OTA bases stay. The OTA of a device reads its port (scripts/ota_payload.sh): make it before
# building another device, or keep every port with HYOS_KEEP_PORTS=1.
prune_other_ports() {
    local dir
    [[ ${HYOS_KEEP_PORTS:-0} != 1 ]] || return 0
    for dir in "$vb_out"/port/*-lineage; do
        [[ -d $dir/state && $dir != "$vb_out/port/$vb_dev-lineage" ]] || continue
        info "- Removing the port of ${dir##*/} ($(du -sh -- "$dir" 2>/dev/null | cut -f1)): only $vb_dev keeps its port (HYOS_KEEP_PORTS=1 keeps them all)"
        run rm -rf -- "$dir"
    done
}
stage_base() { prune_other_ports; port_stage base; }
stage_patches() { port_stage patches; }
stage_apps() { port_stage apps; }
stage_images() {
    local commands=("$IMAGES" build)
    [[ -x $IMAGES ]] || fail "Image generator not found: $IMAGES"
    "$IMAGES" check-deps
    # Kernel slot for the ShitBootloader loader (platforms/exynos990/port/system/Kernel slots for the ShitBootloader):
    # the real kernel boot.img goes into system before system.img is built (scripts/kernel_slot.sh).
    if [[ -e $vb_out/port/$vb_dev-lineage/fs/system/system/etc/hyos990/boot_slot.img ]]; then
        info "--> Kernel slot images (ShitBootloader loader)"
        run bash "$ROOT/scripts/kernel_slot.sh" "$vb_dev" --port "$vb_out/port/$vb_dev-lineage" \
            --kernel "$vb_out/kernel/out-lineage/$vb_dev" --output "$vb_out/package/$vb_dev-lineage" \
            --boot-base "$vb_vendor/stock/boot.img" --install
    fi
    commands+=("${VB_IMAGES[@]}")
    [[ -z $device ]] || commands+=(--device "$device")
    [[ $pkg_fast == false ]] || commands+=(--fast)
    info "--> Images"
    run "${commands[@]}"
}
stage_package() {
    local commands=("$PACKAGE" build)
    [[ -x $PACKAGE ]] || fail "Packager not found: $PACKAGE"
    "$PACKAGE" check-deps
    [[ -z $device ]] || commands+=(--device "$device")
    commands+=("${VB_PACKAGE[@]}")
    [[ $pkg_fast == false ]] || commands+=(--fast)
    [[ $pkg_no_kernel == false ]] || commands+=(--no-kernel)
    [[ -z $pkg_format ]] || commands+=(--format "$pkg_format")
    [[ -z $pkg_avb_flags ]] || commands+=(--avb-flags "$pkg_avb_flags")
    [[ -z $pkg_userdata_size ]] || commands+=(--userdata-size "$pkg_userdata_size")
    info "--> Packages"
    run "${commands[@]}"
}

[[ " ${stages[*]} " != *' download '* ]] || preflight_download
if [[ $dry_run == false && " ${stages[*]} " != *' deps '* ]]; then
    "$DEPENDENCIES" check-build
fi
total=${#stages[@]} index=0
info "Selected device: $vb_dev ($HYOS_DEV_MODEL, platform $HYOS_DEV_PLATFORM)"
for stage in "${stages[@]}"; do
    index=$((index + 1))
    info "==> Stage $index/$total: $stage"
    "stage_$stage"
    info "==> Stage finished: $stage"
done
if [[ $dry_run == true ]]; then
    info 'Dry run finished; nothing was installed, downloaded or extracted.'
else
    info 'Build finished.'
fi
