#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Per-target packaging test with a common base: simulated kernel, AVB and super.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
work=$(mktemp -d "$ROOT/out/test-package-base.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
mkdir -p "$work/scripts" "$work/bin"
cp -- "$ROOT/scripts/package.sh" "$ROOT/scripts/progress.sh" "$ROOT/scripts/patch_vbmeta.sh" "$ROOT/scripts/windows_share.sh" "$work/scripts/"
cp -- "$ROOT/scripts/device.sh" "$work/scripts/"
cp -r -- "$ROOT/devices" "$ROOT/platforms" "$work/"
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$work/tools" HYOS_PROGRESS=0
cat > "$work/scripts/dependencies.sh" <<'MOCK'
export PATH="$ROOT/bin:$PATH"
hyos_check_dependencies() { :; }
MOCK
cat > "$work/scripts/bootimg.sh" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
case $1 in
    boot-unpack)
        mkdir -p "$3/rd"
        printf factory > "$3/rd/fstab.exynos990"
        (cd "$3/rd" && printf 'fstab.exynos990\n' | cpio -o -H newc --quiet | gzip -n) > "$3/ramdisk" ;;
    boot-repack) printf '%s\n' "$*" >> "$HYOS_OUT_DIR/boot-args.log"; cp -- "$2" "$3" ;;
    *) exit 1 ;;
esac
MOCK
cat > "$work/scripts/avb.sh" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
if [[ ${HYOS_TEST_HOLD:-} == 1 && $1 == sign && ! -e $HYOS_OUT_DIR/hold-ready ]]; then
    touch "$HYOS_OUT_DIR/hold-ready"
    for (( retry=0; retry<300; retry++ )); do
        [[ ! -f $HYOS_OUT_DIR/hold-release ]] || break
        sleep 0.03
    done
    [[ -f $HYOS_OUT_DIR/hold-release ]] || exit 99
fi
case $1 in
    sign|verify|verify-images) : ;;
    vbmeta)
        shift
        while [[ $# -gt 0 ]]; do
            if [[ $1 == --output ]]; then printf vbmeta > "$2"; exit; fi
            shift
        done
        exit 1 ;;
    *) exit 1 ;;
esac
MOCK
cat > "$work/bin/lpmake" <<'MOCK'
#!/usr/bin/env bash
while [[ $# -gt 0 ]]; do
    if [[ $1 == --output ]]; then printf super > "$2"; exit; fi
    shift
done
exit 1
MOCK
chmod +x "$work/scripts/"*.sh "$work/bin/lpmake"
# Fixed AVB inputs of configs/avb (factory vbmeta and the boot/dtbo templates; the mocked avb.sh
# does not read the templates).
stock="$work/configs/avb"
mkdir -p "$stock"
printf 'image_size = 1\n' > "$stock/boot.toml"
printf 'image_size = 1\n' > "$stock/dtbo.toml"
{ printf AVB0; head -c 14 /dev/zero; printf "\002\100"; head -c 236 /dev/zero; printf samsung-signature; } > "$stock/vbmeta-SM-G986B.img"
for target in y2s y2slte; do
    images="$HYOS_OUT_DIR/images/$target"
    kernel="$HYOS_OUT_DIR/kernel/out/$target"
    mkdir -p "$images" "$kernel" "$HYOS_OUT_DIR/port/$target/fs/vendor/etc"
    if [[ $target == y2slte ]]; then
        mkdir -p "$HYOS_OUT_DIR/port/$target/fs/system/system/etc/hyos990"
        printf 'bootloader\n' > "$HYOS_OUT_DIR/port/$target/fs/system/system/etc/hyos990/fatal-reboot-target"
    fi
    printf 'system\n' > "$images/images.txt"
    printf system > "$images/system.img"
    for partition in product vendor odm system_ext mnt/vendor/mi_ext; do
        printf '%s /%s erofs ro wait,logical,first_stage_mount\n' "${partition##*/}" "$partition"
    done > "$HYOS_OUT_DIR/port/$target/fs/vendor/etc/fstab.exynos990"
    printf common-kernel > "$kernel/Image"
    printf boot-extremekrnl > "$kernel/boot.img"
    printf common-dtb > "$kernel/dtb.img"
    printf 'overlay-%s' "$target" > "$kernel/dtbo.img"
    [[ $target != y2slte ]] || printf overlay-y2s > "$kernel/dtbo-y2s.img"
    bash "$work/scripts/package.sh" build --device "$target" --format odin-direct --fast > "$work/$target.log" 2>&1
    packages=("$HYOS_OUT_DIR/package/$target/"*.tar.md5)
    tar -xOf "${packages[0]}" vbmeta.img.lz4 | lz4 -dc > "$work/vbmeta-$target"
    [[ $(od -An -tu1 -j123 -N1 "$work/vbmeta-$target" | tr -d ' ') == 3 ]]
    [[ $(head -c 123 "$stock/vbmeta-SM-G986B.img" | sha256sum) == $(head -c 123 "$work/vbmeta-$target" | sha256sum) ]]
    [[ $(tail -c +125 "$stock/vbmeta-SM-G986B.img" | sha256sum) == $(tail -c +125 "$work/vbmeta-$target" | sha256sum) ]]
    tar -xOf "${packages[0]}" dtbo.img.lz4 | lz4 -dc > "$work/overlay-$target"
    [[ $(sha256sum < "$kernel/dtbo.img") == $(sha256sum < "$work/overlay-$target") ]]
    tar -xOf "${packages[0]}" boot.img.lz4 | lz4 -dc > "$work/boot-$target"
    [[ $(sha256sum < "$kernel/boot.img") == $(sha256sum < "$work/boot-$target") ]]
done
grep -q -- '--fatal-reboot-target bootloader' "$HYOS_OUT_DIR/boot-args.log"
echo 'OK: 5G and LTE packages use the factory vbmeta of configs/avb and the target DTBO; module passes the fatal target'
# AP integration with the simulated userdata/cache generator; the real
# filesystems are checked by test_recovery_images.sh.
cat > "$work/scripts/recovery_images.sh" <<'MOCK'
#!/usr/bin/env bash
set -Eeuo pipefail
[[ $2 == auto || $2 == 2147483648 ]]
unzip -t "$1" > /dev/null
cp -- "$1" "$3/userdata.img"
printf 'install /sdcard/HyOS990.zip\nformat data\nreboot system\n' > "$3/cache.img"
MOCK
printf '#!/usr/bin/env bash\nexit 0\n' > "$work/bin/updater"
chmod +x "$work/bin/updater"
for target in y2s y2slte; do
    truncate -s 4096 "$HYOS_OUT_DIR/images/$target/system.img"
    bash "$work/scripts/package.sh" build --device "$target" --format odin --fast > "$work/recovery-$target.log" 2>&1 || { cat "$work/recovery-$target.log"; exit 1; }
    packages=("$HYOS_OUT_DIR/package/$target/"*.tar.md5)
    tar -tf "${packages[0]}" > "$work/members"
    grep -qx userdata.img.lz4 "$work/members"
    grep -qx cache.img.lz4 "$work/members"
    if grep -qx super.img.lz4 "$work/members"; then exit 1; fi
    tar -xOf "${packages[0]}" userdata.img.lz4 | lz4 -dc > "$work/embedded-zip"
    unzip -p "$work/embedded-zip" META-INF/com/google/android/updater-script > "$work/edify"
    grep -q "HyOS990 for the $([[ $target == y2s ]] && printf 'Galaxy S20+ 5G (G986B)' || printf 'Galaxy S20+ LTE / Galaxy S20+ 5G (G985F/G986B)')" "$work/edify"
    grep -q 'assert(package_extract_file("boot.img"' "$work/edify"
    [[ $(sha256sum < "$work/embedded-zip") == $(sha256sum < "$HYOS_OUT_DIR/package/$target/HyOS990_$([[ $target == y2s ]] && printf y2s || printf S20Plus)_$(date +%Y%m%d).zip") ]]
done
echo 'OK: TWRP AP includes userdata/cache and the target ZIP; direct super stays in the odin-direct format'
bash "$work/scripts/package.sh" build --device y2s --no-kernel --format all --userdata-size 2147483648 --fast > "$work/no-kernel.log" 2>&1 || { cat "$work/no-kernel.log"; exit 1; }
packages=("$HYOS_OUT_DIR/package/y2s/"*.tar.md5)
tar -tf "${packages[0]}" > "$work/no-kernel-members"
grep -qx userdata.img.lz4 "$work/no-kernel-members"
if grep -Eq '^(boot|dtbo).img.lz4$' "$work/no-kernel-members"; then exit 1; fi
echo 'OK: all format accepts explicit size and the no-kernel test mode'
# A partially rebuilt kernel must never reuse the old artifacts.
touch "$HYOS_OUT_DIR/kernel/out/y2slte/.hyos-kernel-incomplete"
if bash "$work/scripts/package.sh" build --device y2slte --format odin --fast > "$work/incomplete.log" 2>&1; then
    echo 'FAILED: package accepted an incomplete kernel' >&2; exit 1
fi
grep -q 'Incomplete kernel build' "$work/incomplete.log"
echo 'OK: packaging refuses a kernel with an incomplete build'
# The LTE kernel ZIP does not depend on the partition images.
rm -- "$HYOS_OUT_DIR/kernel/out/y2slte/.hyos-kernel-incomplete"
bash "$work/scripts/package.sh" build --device y2slte --format kernel --images "$work/no-images" --output "$work/kernel-standalone" > "$work/kernel-standalone.log" 2>&1 || { cat "$work/kernel-standalone.log"; exit 1; }
zipfile="$work/kernel-standalone/HyOS990_kernel_S20Plus_$(date +%Y%m%d).zip"
unzip -t "$zipfile" > /dev/null
unzip -p "$zipfile" META-INF/com/google/android/updater-script > "$work/kernel-edify"
grep -q 'is_substring("G985F"' "$work/kernel-edify"
grep -q 'HyOS990 kernel for the Galaxy S20+ LTE / Galaxy S20+ 5G (G985F/G986B)' "$work/kernel-edify"
grep -q 'assert(package_extract_file("boot.img"' "$work/kernel-edify"
[[ $(unzip -Z1 "$zipfile" | grep -c '\.img$') == 3 ]]
# dtbo_for EDIFY MODEL: the DTBO an installer script flashes for a bootloader string (edify subset).
dtbo_for() {
    perl -0e 'my($f,$bl)=@ARGV; open F,"<",$f; my $s=<F>; my $pos=0;
        my($refuse)=$s=~/^if (.*?) then\n    abort/m; my $ok=0; while($refuse=~/is_substring\("([^"]+)"/g){ $ok=1 if index($bl,$1)>=0 } if(!$ok){print "refused"; exit}
        while($s=~/if is_substring\("([^"]+)", getprop\("ro\.bootloader"\)\) then\n.*?\n\s*assert\(package_extract_file\("([^"]+)"/g){ if(index($bl,$1)>=0){print $2; exit} }
        print "none"' "$1" "$2"
}
for e in "$work/kernel-edify" "$work/edify"; do
    [[ $(dtbo_for "$e" G985FXXSNHXL1) == dtbo_y2slte.img ]] || { echo "FAILED: LTE DTBO in $e" >&2; exit 1; }
    [[ $(dtbo_for "$e" G986BXXSNHYB1) == dtbo_y2s.img ]] || { echo "FAILED: 5G DTBO in $e" >&2; exit 1; }
    [[ $(dtbo_for "$e" G980FXXSNHXL1) == refused ]] || { echo "FAILED: S20 accepted in $e" >&2; exit 1; }
    [[ $(grep -c "then$" "$e") == $(grep -o "endif;" "$e" | wc -l) ]] || { echo "FAILED: unbalanced if in $e" >&2; exit 1; }
    # The model is checked before the first write.
    [[ $(grep -n "ro.bootloader" "$e" | head -1 | cut -d: -f1) -lt $(grep -nE "run_program|package_extract_file" "$e" | head -1 | cut -d: -f1) ]]
done
[[ $(unzip -p "$zipfile" dtbo_y2slte.img) == overlay-y2slte && $(unzip -p "$zipfile" dtbo_y2s.img) == overlay-y2s ]]
# The kernel slot step (ShitBootloader) must be valid edify too, and a broken script must be refused.
port_lte="$HYOS_OUT_DIR/port/y2slte"; slot_dir="$port_lte/fs/system/system/etc/hyos990"
mkdir -p "$HYOS_OUT_DIR/package/y2slte/kernel-slot"; printf slot > "$slot_dir/boot_slot.img"; printf slot > "$HYOS_OUT_DIR/package/y2slte/kernel-slot/boot_slot.img"; printf loader > "$HYOS_OUT_DIR/package/y2slte/kernel-slot/loader.img"
bash "$work/scripts/package.sh" build --device y2slte --format zip --fast > "$work/slot.log" 2>&1 || { cat "$work/slot.log"; exit 1; }
unzip -p "$HYOS_OUT_DIR/package/y2slte/HyOS990_S20Plus_$(date +%Y%m%d).zip" META-INF/com/google/android/updater-script | grep -q "ShitBootloader"
sed "s,\[ x\$l = xhyos_rescue \],[ \\\\\"\$l\\\\\" = hyos_rescue ]," "$work/scripts/package.sh" > "$work/scripts/package-broken.sh"
if cmp -s "$work/scripts/package.sh" "$work/scripts/package-broken.sh"; then echo "FAILED: the broken variant was not made" >&2; exit 1; fi
if bash "$work/scripts/package-broken.sh" build --device y2slte --format zip --fast > "$work/broken.log" 2>&1; then echo "FAILED: invalid edify accepted" >&2; exit 1; fi
grep -q "invalid updater-script" "$work/broken.log"
rm "$slot_dir/boot_slot.img"
echo "OK: the shared ZIPs flash the DTBO of the phone and refuse other models before writing"
rm "$HYOS_OUT_DIR/kernel/out/y2slte/dtbo-y2s.img"
if bash "$work/scripts/package.sh" build --device y2slte --format kernel --output "$work/no-dtbo" > "$work/no-dtbo.log" 2>&1; then echo "FAILED: accepted without the y2s DTBO" >&2; exit 1; fi
grep -q "dtbo-y2s.img missing" "$work/no-dtbo.log"
printf overlay-y2s > "$HYOS_OUT_DIR/kernel/out/y2slte/dtbo-y2s.img"
if bash "$work/scripts/package.sh" build --device y2slte --format kernel --avb-flags 0 --output "$work/signed" > "$work/signed.log" 2>&1; then echo "FAILED: signed vbmeta with two DTBOs" >&2; exit 1; fi
port_lte="$HYOS_OUT_DIR/port/y2slte"
mkdir -p "$port_lte/state"
touch "$port_lte/state/incomplete"
if bash "$work/scripts/package.sh" build --device y2slte --format kernel --output "$work/port-incomplete" > "$work/port-incomplete.log" 2>&1; then
    echo 'FAILED: package accepted an incomplete port' >&2; exit 1
fi
grep -q 'Incomplete port' "$work/port-incomplete.log"
rm -- "$port_lte/state/incomplete"
fstab_lte="$port_lte/fs/vendor/etc/fstab.exynos990"
cp "$fstab_lte" "$work/fstab-good"
sed '/^product /d' "$work/fstab-good" > "$fstab_lte"
if bash "$work/scripts/package.sh" build --device y2slte --format kernel --output "$work/fstab-invalid" > "$work/fstab-invalid.log" 2>&1; then
    echo 'FAILED: package accepted an fstab without EROFS Product' >&2; exit 1
fi
grep -q 'without an EROFS mount for /product' "$work/fstab-invalid.log"
cp "$work/fstab-good" "$fstab_lte"
echo 'OK: packaging refuses an incomplete port and an fstab without EROFS Product'
# BOOTLOADER_MENU=yes: the ShitBootloader (simulated) wraps the signed boot.img; without the key it is never called.
menu_slots="$HYOS_OUT_DIR/port/y2s/fs/system/system/etc/hyos990"
mkdir -p "$work/sbl-repo/scripts"
cat > "$work/sbl-repo/scripts/build.sh" <<'MOCK'
#!/usr/bin/env bash
set -euo pipefail
[[ $1 == --base && $3 == --model && $5 == --out ]]
mkdir -p "$6"; { printf 'sbl-%s:' "$4"; cat -- "$2"; } > "$6/ShitBootloader_$4.img"
touch "$6/ShitBootloader_$4.zip"
MOCK
kernel_zip() { HYOS_SBL_DIR="$1" bash "$work/scripts/package.sh" build --device y2s --format kernel --output "$2" > "$2.log" 2>&1; }
kernel_zip "$work/missing-sbl" "$work/menu-off" || { cat "$work/menu-off.log"; exit 1; }
conf_menu="$work/devices/y2s/device.conf"; cp "$conf_menu" "$work/device-good.conf"
printf '\nBOOTLOADER_MENU=yes\n' >> "$conf_menu"
kernel_zip "$work/sbl-repo" "$work/menu-on" || { cat "$work/menu-on.log"; exit 1; }
[[ $(unzip -p "$work/menu-on/"*.zip boot.img) == "sbl-G986B:$(unzip -p "$work/menu-off/"*.zip boot.img)" ]]
if kernel_zip "$work/missing-sbl" "$work/menu-missing"; then echo 'FAILED: packaged without the ShitBootloader' >&2; exit 1; fi
grep -q 'ShitBootloader not found' "$work/menu-missing.log"
mkdir -p "$menu_slots"; printf slot > "$menu_slots/boot_slot.img"
if kernel_zip "$work/sbl-repo" "$work/menu-slots"; then echo 'FAILED: menu and kernel slots together' >&2; exit 1; fi
grep -q 'use only one of them' "$work/menu-slots.log"
rm "$menu_slots/boot_slot.img"
{ cat "$work/device-good.conf"; printf '\nBOOTLOADER_MENU=maybe\n'; } > "$conf_menu"
if kernel_zip "$work/sbl-repo" "$work/menu-invalid"; then echo 'FAILED: invalid BOOTLOADER_MENU accepted' >&2; exit 1; fi
cp "$work/device-good.conf" "$conf_menu"
echo 'OK: BOOTLOADER_MENU wraps the boot.img, only when set, and refuses invalid setups'
# The second run must wait, without deleting the work of the first one.
concurrent="$work/concurrent"
mkdir -p "$concurrent/.work"
printf preserve > "$concurrent/.work/legacy-marker"
HYOS_TEST_HOLD=1 bash "$work/scripts/package.sh" build --device y2slte --format kernel --output "$concurrent" > "$work/first.log" 2>&1 &
first_pid=$!
for (( retry=0; retry<150; retry++ )); do
    [[ ! -f $HYOS_OUT_DIR/hold-ready ]] || break
    sleep 0.03
done
[[ -f $HYOS_OUT_DIR/hold-ready ]]
shopt -s nullglob
active_work=("$concurrent"/.work.??????)
[[ ${#active_work[@]} == 1 ]]
printf active > "${active_work[0]}/marker"
bash "$work/scripts/package.sh" build --device y2slte --format kernel --output "$concurrent" > "$work/second.log" 2>&1 &
second_pid=$!
for (( retry=0; retry<150; retry++ )); do
    ! grep -q 'waiting for it to finish' "$work/second.log" || break
    sleep 0.03
done
grep -q 'waiting for it to finish' "$work/second.log"
[[ -f ${active_work[0]}/marker ]]
touch "$HYOS_OUT_DIR/hold-release"
wait "$first_pid"
wait "$second_pid"
[[ -f $concurrent/.work/legacy-marker ]]
unzip -t "$concurrent/HyOS990_kernel_S20Plus_$(date +%Y%m%d).zip" > /dev/null
active_work=("$concurrent"/.work.??????)
[[ ${#active_work[@]} == 0 ]]
echo 'OK: packaging runs serialized, temporaries isolated and legacy directory preserved'
