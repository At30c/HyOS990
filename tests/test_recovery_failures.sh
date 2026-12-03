#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Fatal init routes to recovery and boot header v2, without kernel, network or device.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
mkdir -p "$ROOT/out/tmp"
work=$(mktemp -d "$ROOT/out/tmp/test-fastboot.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
export HYOS_PORT_DIR="$work/fs" HYOS_BUILD_DIR="$work/build"
mkdir -p "$HYOS_PORT_DIR/system/system/etc/init" "$HYOS_PORT_DIR/vendor/etc/init" "$HYOS_BUILD_DIR"
rc="$HYOS_PORT_DIR/system/system/etc/init/test.rc"
cat > "$rc" <<'RC'
# reboot_on_failure reboot,bootloader,comment
service test /system/bin/test
    reboot_on_failure reboot,bootloader,bootstrap-apexd-failed
    critical window=0 target=zygote-fatal
    shutdown critical
    onrestart restart other
service other /system/bin/other
    critical
    reboot_on_failure reboot,vold-failed
on property:sys.example=1
    reboot bootloader
RC
printf 'service v /vendor/bin/v\n    reboot_on_failure reboot,recovery,vendor-failed\n' > "$HYOS_PORT_DIR/vendor/etc/init/v.rc"
bash "$ROOT/port/system/Failures to recovery/apply.sh"
grep -qx '    reboot_on_failure reboot,bootloader,bootstrap-apexd-failed' "$rc"
grep -qx '    reboot_on_failure reboot,bootloader,vold-failed' "$rc"
grep -qx '    critical window=0 target=bootloader' "$rc"
grep -qx '    critical target=bootloader' "$rc"
grep -qx '    shutdown critical' "$rc"
grep -qx '    reboot bootloader' "$rc"
grep -qx '# reboot_on_failure reboot,bootloader,comment' "$rc"
grep -qx '    reboot_on_failure reboot,bootloader,vendor-failed' "$HYOS_PORT_DIR/vendor/etc/init/v.rc"
hash=$(sha256sum < "$rc")
bash "$ROOT/port/system/Failures to recovery/apply.sh"
[[ $(sha256sum < "$rc") == "$hash" ]]
# Minimal boot v2, with a cmdline that fills both header fields.
head -c 2048 /dev/zero > "$work/stock.img"
printf 'ANDROID!' | dd of="$work/stock.img" conv=notrunc status=none
printf '\000\010\000\000' | dd of="$work/stock.img" bs=1 seek=36 conv=notrunc status=none
printf '\002\000\000\000' | dd of="$work/stock.img" bs=1 seek=40 conv=notrunc status=none
printf '\174\006\000\000' | dd of="$work/stock.img" bs=1 seek=1644 conv=notrunc status=none
padding=$(printf '%0600d' 0)
printf 'keep=1 padding=%s androidboot.init_fatal_reboot_target=recovery androidboot.init_fatal_panic=true' "$padding" > "$work/cmdline"
head -c 512 "$work/cmdline" | dd of="$work/stock.img" bs=1 seek=64 conv=notrunc status=none
tail -c +513 "$work/cmdline" | dd of="$work/stock.img" bs=1 seek=608 conv=notrunc status=none
hash=$(sha256sum < "$work/stock.img")
"$ROOT/scripts/bootimg.sh" boot-repack "$work/stock.img" "$work/patched.img" --fatal-reboot-target recovery
read_cmdline() { { dd if="$1" bs=1 skip=64 count=512 status=none; dd if="$1" bs=1 skip=608 count=1024 status=none; } | tr -d '\0'; }
cmd=$(read_cmdline "$work/patched.img")
[[ $cmd == "keep=1 padding=$padding androidboot.init_fatal_reboot_target=recovery androidboot.init_fatal_panic=false" ]]
[[ $(sha256sum < "$work/stock.img") == "$hash" ]]
"$ROOT/scripts/bootimg.sh" boot-repack "$work/patched.img" "$work/repeated.img" --fatal-reboot-target recovery
[[ $(read_cmdline "$work/repeated.img") == "$cmd" ]]
if "$ROOT/scripts/bootimg.sh" boot-repack "$work/stock.img" "$work/invalid.img" --fatal-reboot-target download > /dev/null 2>&1; then exit 1; fi
echo 'OK: fatal routes to recovery, reason preserved, normal commands intact, reapplication and full v2 cmdline'
