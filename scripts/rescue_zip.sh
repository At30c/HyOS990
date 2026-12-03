#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: rescue ZIPs for the recovery (OrangeFox), in case an update or the ShitBootloader
# loader fails (01/12/2026). By At30c, GPL-3.0-or-later.
#
#   HyOS990_rescue_boot_<device>_<date>.zip
#       Flashes a plain boot.img (kernel + HyperOS first stage, no loader) and the DTBO, and resets
#       the ShitBootloader counters on CACHE. The slots in misc are left alone: the kernel picks the
#       slot itself (patch 0001). Safe in every state.
#   HyOS990_rescue_slot_a_<device>_<date>.zip
#       The same, then back to slot _a: zeroes bootloader_control (misc 2048) and the virtual A/B
#       message (misc 32768) and removes /metadata/ota, as the full ROM ZIP does, so the kernel
#       starts slot _a and the pending update is dropped. Use it when slot _b of an update does not
#       boot. After an update that booted and merged, slot _a holds the previous system.
#
# Usage: bash scripts/rescue_zip.sh DEVICE --boot BOOT.img --dtbo DTBO.img [--output DIR]
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
fail() { echo "Error: $*" >&2; exit 1; }
device='' boot='' dtbo='' output=''
while (( $# )); do
    case $1 in
        --boot|--dtbo|--output)
            (( $# >= 2 )) || fail "missing value for $1"
            case $1 in --boot) boot=$2 ;; --dtbo) dtbo=$2 ;; --output) output=$2 ;; esac
            shift 2 ;;
        -h|--help) sed -n '3,17p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
        [a-z0-9]*) device=$1; shift ;;
        *) fail "unknown option: $1" ;;
    esac
done
hyos_load_device "${device:?pass the device}" || exit 1
[[ -f $boot && $(head -c 8 -- "$boot") == 'ANDROID!' ]] || fail "--boot is not a boot.img: $boot"
[[ -f $dtbo ]] || fail "--dtbo missing: $dtbo"
# A loader boot.img would defeat the purpose: refuse one with /sbl/loader in its ramdisk.
if strings -n 10 -- "$boot" | grep -q 'ShitBootloader_loader'; then fail "$boot looks like a ShitBootloader loader image."; fi
updater=$(command -v updater) || fail 'updater missing (bash scripts/dependencies.sh install package).'
output=${output:-"$HYOS_OUT_DIR/package/$device-lineage/rescue"}
mkdir -p -- "$output"
work=$(mktemp -d "$output/.work.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
date=$(date +%Y%m%d) model=$HYOS_DEV_MODEL

common() {
    cat <<EOF
# HyOS990 rescue ($1), scripts/rescue_zip.sh.
ui_print(" ");
ui_print("HyOS990 rescue: $1 ($model)");
ui_print(" ");
if !is_substring("$model", getprop("ro.bootloader")) then
    abort("This package is for the $model (ro.bootloader=" + getprop("ro.bootloader") + ").");
endif;
ui_print("Flashing the plain boot.img and the DTBO...");
assert(package_extract_file("boot.img", "/dev/block/by-name/boot"));
assert(package_extract_file("dtbo.img", "/dev/block/by-name/dtbo"));
ui_print("Resetting the ShitBootloader counters...");
run_program("/sbin/sh", "-c", "mount /cache 2>/dev/null; d=/cache/shitbootloader; [ -d \$d ] || exit 0; rm -f \$d/kexec_pending \$d/kexec_reached \$d/kexec_enable; echo 0 > \$d/boot_failures; sync; exit 0");
EOF
}

make_zip() { # make_zip NAME SCRIPT
    local z="$work/$1"
    mkdir -p -- "$z/META-INF/com/google/android"
    install -m 0755 -- "$updater" "$z/META-INF/com/google/android/update-binary"
    printf '%s\n' "$2" > "$z/META-INF/com/google/android/updater-script"
    cp -- "$boot" "$z/boot.img"
    cp -- "$dtbo" "$z/dtbo.img"
    rm -f -- "$output/$1.zip"
    (cd -- "$z" && zip -q -r -X "$output/$1.zip" META-INF boot.img dtbo.img)
    printf -- '- %s\n' "$output/$1.zip" >&2
}

make_zip "HyOS990_rescue_boot_${device}_$date" "$(common 'plain boot, slots unchanged'
printf 'ui_print("Done. The slot in use is unchanged.");\n')"

make_zip "HyOS990_rescue_slot_a_${device}_$date" "$(common 'plain boot and slot _a'
cat <<'EOF'
ui_print("Back to slot _a (bootloader_control and virtual A/B message zeroed)...");
assert(run_program("/sbin/sh", "-c", "dd if=/dev/zero of=/dev/block/by-name/misc bs=1 seek=2048 count=32 conv=notrunc && dd if=/dev/zero of=/dev/block/by-name/misc bs=1 seek=32768 count=64 conv=notrunc && sync") == 0);
run_program("/sbin/sh", "-c", "mount /metadata 2>/dev/null; rm -rf /metadata/ota; sync; exit 0");
ui_print("Done. The next boot starts slot _a.");
EOF
)"

{
    printf 'boot.img sha256: %s\ndtbo.img sha256: %s\n' "$(sha256sum < "$boot" | cut -c1-64)" "$(sha256sum < "$dtbo" | cut -c1-64)"
    (cd -- "$output" && sha256sum -- HyOS990_rescue_*_"$date".zip)
} > "$output/SHA256SUMS"
cat -- "$output/SHA256SUMS" >&2
