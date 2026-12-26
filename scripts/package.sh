#!/usr/bin/env bash
# HyOS990: package stage. Builds, from out/images/<device>/ and the kernel:
#   - ZIP inside a sparse F2FS userdata and an ext4 cache with OpenRecoveryScript for TWRP;
#   - direct sparse super.img, only with --format odin-direct;
#   - AP_HyOS990_<device>.tar.md5 for Odin (factory AP format: GNU tar,
#     LZ4 frame images with 1 MB blocks and content size, md5 line);
#   - HyOS990_<device>.zip recovery package (AOSP updater, dynamic_partitions_op_list,
#     <partition>.new.dat.br + .transfer.list written with block_image_update);
#   - HyOS990_kernel_<device>_<date>.zip with only boot and dtbo, restricted to the device model.
# The zip follows build_flashable_zip.sh from UN1CA (Salvo Giangreco,
# GPL-3.0-or-later); the transfer.list is generated here in Bash (img2sdat is Python).
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
trap 'echo "Packaging interrupted. Run the same command to redo it." >&2; exit 130' INT
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/device.sh"
source "$ROOT/scripts/progress.sh"
source "$ROOT/scripts/windows_share.sh"

help() {
    cat <<'EOF'
Usage: scripts/package.sh [build] [options]
       scripts/package.sh check-deps

Options:
  --device DEVICE     a device of devices/ (default y2s)
  --images DIRECTORY  Partition images (default: out/images/<device>)
  --port DIRECTORY    port work_dir, source of the ramdisk fstab (default: out/port/<device>)
  --kernel DIRECTORY  Kernel output (default: out/kernel/out/<device>)
  --output DIRECTORY  Destination (default: out/package/<device>)
  --format FORMAT     all (default), odin (userdata/cache for TWRP),
                      odin-direct (super in the AP), zip or kernel (kernel ZIP only)
  --userdata-size N   auto (default, from the ZIP) or USERDATA size in bytes
  --no-kernel         No boot/dtbo (only to test the chain; the factory kernel has
                      no EROFS and the port would not boot with it)
  --fast              fast brotli and lz4 (tests)
  --avb-flags N       vbmeta flags: 3 = disabled (Samsung/TWRP default), 0 = experimental signed mode

The boot.img starts from the boot base of the kernel stage and gets the port vendor fstab
(VENDOR_FSTAB of platform.conf) in its own ramdisk. By default, keeps the Samsung vbmeta and changes
only its flags to 3, without re-signing (scripts/patch_vbmeta.sh, derived from UN1CA).
The image footers are checked separately. Requires an unlocked bootloader.
The default AP replaces USERDATA and CACHE. Boot into TWRP after flashing; it installs
the ZIP from /sdcard, formats /data and reboots. Formatting also deletes the ZIP.
auto sizes the temporary image from the ZIP; TWRP recreates /data on the real partition.
EOF
}

action=build device=y2s images='' port='' kernel='' boot_base='' output='' format=all with_kernel=true fast=false avb_flags=3 userdata_size=auto
if [[ $# -gt 0 && ( $1 == build || $1 == check-deps ) ]]; then action=$1; shift; fi
while [[ $# -gt 0 ]]; do
    option=$1; shift
    case $option in
        --help|-h) help; exit 0 ;;
        --no-kernel) with_kernel=false; continue ;;
        --fast) fast=true; continue ;;
        --device|--images|--port|--kernel|--boot-base|--output|--format|--avb-flags|--userdata-size) ;;
        *) fail "Unknown option: $option" ;;
    esac
    [[ $# -gt 0 && -n $1 ]] || fail "Provide a value for $option."
    case $option in
        --device) device=$1 ;; --images) images=$1 ;; --port) port=$1 ;;
        --boot-base) boot_base=$1 ;;
        --kernel) kernel=$1 ;; --output) output=$1 ;; --format) format=$1 ;; --avb-flags) avb_flags=$1 ;;
        --userdata-size) userdata_size=$1 ;;
    esac
    shift
done
hyos_check_dependencies package "$action"
[[ $action != check-deps ]] || exit 0
hyos_load_device "$device" || fail "Invalid device: $device"
# One ROM for several models (SHARED_DEVICES, scripts/device.sh): the ZIPs carry one DTBO per model and
# flash the one of the phone. SHARED lists "<device> <model>", the device of this build first.
mapfile -t SHARED < <(cut -d'|' -f1,3 --output-delimiter=' ' <<< "$HYOS_DEV_SHARED_TABLE")
model=$(hyos_shared_models | paste -sd'/')
dev_names=$(cut -d'|' -f2 <<< "$HYOS_DEV_SHARED_TABLE" | paste -sd'/' | sed 's,/, / ,g')
pkg_name=$(hyos_package_name)
# Installation ZIPs made by this run, copied to the Windows folder at the end (under WSL only).
made=()
# First-stage fstab of the vendor (platform.conf VENDOR_FSTAB, fstab.exynos990 on the Exynos 990).
vendor_fstab=$HYOS_PLAT_VENDOR_FSTAB
case $format in all|odin|odin-direct|zip|kernel) ;; *) fail "--format must be all, odin, odin-direct, zip or kernel." ;; esac
[[ $format != kernel || $with_kernel == true ]] || fail '--format kernel requires the kernel.'
[[ $userdata_size == auto || $userdata_size =~ ^[0-9]{1,15}$ ]] || fail '--userdata-size must be auto or bytes.'
[[ $avb_flags =~ ^[0-3]$ ]] || fail "--avb-flags must be 0 to 3."
images=${images:-"$HYOS_OUT_DIR/images/$device"}
port=${port:-"$HYOS_OUT_DIR/port/$device"}
kernel=${kernel:-"$HYOS_OUT_DIR/kernel/out/$device"}
output=${output:-"$HYOS_OUT_DIR/package/$device"}
# Base of the boot header and ramdisk: the boot.img built by ExtremeKRNL, or another one
# (LineageOS vendor base: the official LineageOS boot.img, whose ramdisk matches its vendor).
boot_base=${boot_base:-"$kernel/boot.img"}
[[ $format == kernel || -f $images/images.txt ]] || fail "Images missing in $images; run the images stage first."
pick() { local -a f=(); shopt -s nullglob; f=($1); shopt -u nullglob; (( ${#f[@]} == 1 )) || fail "One extraction expected in $1."; printf '%s' "${f[0]}"; }
# Fixed AVB inputs in configs/avb (29/11/2026, the Samsung firmware is no longer used): the factory
# SM-G986B vbmeta.img (same for both targets; patched to flags 3 below) and the AVB footer templates
# of the factory boot and dtbo (partition size, algorithm, salt), taken from G986BXXSNHYB2.
avb_dir="$ROOT/$HYOS_DEV_AVB_DIR"
stock_vbmeta="$avb_dir/$HYOS_DEV_AVB_VBMETA"
[[ -f $stock_vbmeta && -f $avb_dir/boot.toml && -f $avb_dir/dtbo.toml ]] || fail "AVB inputs missing in $avb_dir."

# Super layout of the device (devices/<device>/device.conf).
SUPER_SIZE=$HYOS_DEV_SUPER_SIZE GROUP=$HYOS_DEV_SUPER_GROUP GROUP_SIZE=$HYOS_DEV_SUPER_GROUP_SIZE
mkdir -p -- "$output"
output=$(readlink -f -- "$output")
exec {package_lock}> "$output/.package.lock"
if ! flock -n "$package_lock"; then
    info "Another packaging run is using $output; waiting for it to finish."
    flock "$package_lock"
fi
# Never deletes the directory of another run, including one from an earlier version.
work=$(mktemp -d "$output/.work.XXXXXX")
trap 'status=$?; if (( status != 0 )) && [[ -d $work ]]; then info "Temporary files kept for diagnosis: $work"; fi' EXIT
lz4_level=-9; $fast && lz4_level=-1
br_level=6; $fast && br_level=1
PARTS=()
if [[ $format != kernel ]]; then mapfile -t PARTS < <(cut -f1 "$images/images.txt"); fi
# Virtual A/B layout (vendor/Virtual A-B module): the logical partitions of the port fstab carry
# slotselect. The super partitions are then <name>_a in group <group>_a, with an empty <group>_b
# for the update snapshots, and the kernel picks the slot from misc (hyos.ab=1, patch 0017).
AB=false SLOT=''
if [[ -f $port/fs/vendor/etc/$vendor_fstab ]] &&
   awk '$5 ~ /(^|,)logical(,|$)/ && $5 ~ /(^|,)slotselect(,|$)/ { f=1 } END { exit !f }' \
       "$port/fs/vendor/etc/$vendor_fstab"; then
    AB=true SLOT=_a
    info '- Virtual A/B layout: partitions of slot _a, kernel slot selection (hyos.ab=1)'
fi

# --- Kernel: boot.img with the port fstab in the ramdisk, dtbo and vbmeta -------------
if $with_kernel; then
    [[ ! -f $kernel/.hyos-kernel-incomplete ]] || fail "Incomplete kernel build in $kernel; run the kernel stage."
    for f in Image dtb.img dtbo.img $(for s in "${SHARED[@]:1}"; do printf 'dtbo-%s.img ' "${s% *}"; done); do [[ -f $kernel/$f ]] || fail "Incomplete kernel in $kernel ($f missing); run the kernel stage."; done
    [[ -f $boot_base ]] || fail "Boot base missing: $boot_base; run the kernel stage."
    fstab="$port/fs/vendor/etc/$vendor_fstab"
    [[ -f $fstab ]] || fail "Port fstab missing: $fstab"
    [[ ! -e $port/state/incomplete ]] ||
        fail 'Incomplete port; redo base and patches before packaging.'
    for partition in /product /vendor /odm /system_ext /mnt/vendor/mi_ext; do
        # The LineageOS vendor base has no odm partition.
        [[ $partition != /odm || -d $port/fs/odm ]] || continue
        awk -v p="$partition" '$2 == p && $3 == "erofs" { found=1 } END { exit !found }' "$fstab" ||
            fail "Port fstab without an EROFS mount for $partition; redo base and patches."
    done
    for partition in system_dlkm vendor_dlkm; do
        [[ -d $port/fs/$partition ]] || continue
        fstype=erofs
        [[ $partition != system_dlkm ]] || fstype=ext4
        awk -v p="/$partition" -v t="$fstype" '$2 == p && $3 == t { ok=1 } END { exit !ok }' "$fstab" ||
            fail "Port fstab without a $fstype mount for /$partition; redo base and patches."
    done
    info "- boot.img: base ${boot_base#"$HYOS_OUT_DIR/"} with the port fstab"
    "$ROOT/scripts/bootimg.sh" boot-unpack "$boot_base" "$work/boot"
    rd="$work/boot/ramdisk.d"; mkdir -p -- "$rd"
    # gzip or legacy LZ4, depending on the boot base. Same format back.
    case $(od -An -tx1 -N4 "$work/boot/ramdisk" | tr -d ' ') in
        1f8b*) rd_format=gzip; unpack_rd=(gzip -dc) ;;
        02214c18) rd_format=lz4; unpack_rd=(lz4 -dc) ;;
        *) fail 'Unknown ramdisk compression in the boot base.' ;;
    esac
    # The LineageOS ramdisks (LZ4 on the S20+, gzip on the F41) carry device nodes (dev/console,
    # null, kmsg, urandom) that cannot be created without root; first-stage init mounts a tmpfs on
    # /dev and creates its own, and the HyperOS first-stage ramdisk used for A/B has none either.
    nodes=$("${unpack_rd[@]}" "$work/boot/ramdisk" | cpio -itv --quiet 2>/dev/null | awk '$1 ~ /^[cb]/ { print $NF }' | tr '\n' ' ')
    [[ -z $nodes ]] || info "- Ramdisk: device nodes not kept: $nodes"
    (cd -- "$rd" && "${unpack_rd[@]}" ../ramdisk | cpio -idm --quiet --no-absolute-filenames --nonmatching 'dev/?*')
    # First-stage fstab: at the ramdisk root (Samsung, ExtremeKRNL) or in system/etc (LineageOS).
    rd_fstabs=()
    for f in "$vendor_fstab" "system/etc/$vendor_fstab"; do [[ ! -f $rd/$f ]] || rd_fstabs+=("$f"); done
    (( ${#rd_fstabs[@]} )) || fail "$vendor_fstab missing from the boot base ramdisk."
    for f in "${rd_fstabs[@]}"; do install -m 0640 -- "$fstab" "$rd/$f"; done
    if $AB; then
        # Compressed virtual A/B (HyperOS props): the first stage must start snapuserd after an
        # update. The ExtremeKRNL init cannot; the HyperOS generic ramdisk (init_boot) can. Its
        # Android 17 first-stage init, snapuserd, toolbox_ramdisk (with links) and snapuserd.rc
        # are added with the generic ramdisk mount points; the Xiaomi ramdisk build.prop is not
        # (bootimage identity).
        donor=$(hyos_donor_dir) || exit 1
        hyperos_rd=$(bash "$ROOT/scripts/hyperos_ramdisk.sh" --extract "$donor") || fail 'HyperOS first-stage ramdisk unavailable.'
        # The whole generic ramdisk, empty mount points included (second_stage_resources, metadata):
        # without them the first-stage init aborts.
        cp -a -- "$hyperos_rd/." "$rd/"
        rm -f -- "$rd/.ready" "$rd/.layout"
        [[ -d $rd/second_stage_resources && -d $rd/metadata ]] || fail 'HyperOS ramdisk mount points missing.'
        # S-Boot ignores the boot.img command line, so hyos.ab=1 never reaches the kernel; this
        # marker enables the slot selection instead (ExtremeKRNL patch 0020).
        printf '1\n' > "$rd/hyos990.ab"
        info "- Ramdisk: HyperOS first-stage init and snapuserd ($(cat -- "$hyperos_rd/.ready"))"
    fi
    if [[ $rd_format == gzip ]]; then
        (cd -- "$rd" && find . -mindepth 1 | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet | gzip -9n) > "$work/ramdisk.new"
    else
        (cd -- "$rd" && find . -mindepth 1 | LC_ALL=C sort | cpio -o -H newc -R 0:0 --quiet | lz4 -l -12 -c) > "$work/ramdisk.new"
    fi
    fatal_args=()
    fatal_config="$port/fs/system/system/etc/hyos990/fatal-reboot-target"
    if [[ -f $fatal_config ]]; then
        fatal_target=$(cat -- "$fatal_config")
        [[ $fatal_target == bootloader || $fatal_target == recovery ]] || fail "Invalid fatal target in $fatal_config"
        fatal_args=(--fatal-reboot-target "$fatal_target")
        info "- Fatal init failures: target $fatal_target on the boot command line"
    fi
    if $AB; then
        # Without patch 0017 the kernel ignores hyos.ab=1 and init would look for slotless names.
        grep -aq 'hyos_ab: ' "$kernel/Image" && grep -aq '/hyos990.ab' "$kernel/Image" ||
            fail 'Virtual A/B port but the kernel lacks the slot selection (patches 0017 and 0020); run the kernel stage.'
        fatal_args+=(--ab)
    fi
    "$ROOT/scripts/bootimg.sh" boot-repack "$boot_base" "$work/boot.img" \
        --kernel "$kernel/Image" --dtb "$kernel/dtb.img" --ramdisk "$work/ramdisk.new" "${fatal_args[@]}"
    # AVB footer (hash) signed with the project key, at the factory partition size.
    "$ROOT/scripts/avb.sh" sign "$work/boot.img" boot "$avb_dir/boot.toml" --fixed-size || fail 'AVB signing of boot failed.'
    # BOOTLOADER_MENU=yes (device.conf): the ShitBootloader menu (separate repository, HYOS_SBL_DIR,
    # default ../ShitBootloader) becomes /init of this same boot.img and starts the original init;
    # same kernel, no kexec (the S20+ uses the loader of scripts/kernel_slot.sh instead).
    if [[ ${HYOS_DEV_BOOTLOADER_MENU:-} == yes ]]; then
        [[ ! -f $port/fs/system/system/etc/hyos990/boot_slot.img ]] ||
            fail 'BOOTLOADER_MENU=yes and kernel slots in the port: use only one of them.'
        sbl=${HYOS_SBL_DIR:-"$ROOT/../ShitBootloader"}
        [[ -f $sbl/scripts/build.sh ]] || fail "ShitBootloader not found in $sbl (HYOS_SBL_DIR)."
        info '- boot.img: ShitBootloader menu as /init'
        SBL_NDK_DIR="${SBL_NDK_DIR:-$HYOS_TOOLS_DIR/audio/ndk-r25c}" bash "$sbl/scripts/build.sh" \
            --base "$work/boot.img" --model "$HYOS_DEV_MODEL" --out "$work/sbl" || fail 'ShitBootloader build failed.'
        sbl_images=("$work"/sbl/*.img)
        [[ ${#sbl_images[@]} == 1 && -f ${sbl_images[0]} ]] || fail 'One boot.img expected from the ShitBootloader build.'
        mv -f -- "${sbl_images[0]}" "$work/boot.img"
        rm -rf -- "$work/sbl"
        # The SBL build signs with its own key; the footer goes back to the project key.
        "$ROOT/scripts/avb.sh" sign "$work/boot.img" boot "$avb_dir/boot.toml" --fixed-size || fail 'AVB signing of the ShitBootloader boot failed.'
    fi
    # dtbo.img is the one of this device; a shared ROM also gets dtbo-<other>.img (the Image is the
    # same for every model: the model option only selects the overlays).
    cp -- "$kernel/dtbo.img" "$work/dtbo.img"
    for s in "${SHARED[@]:1}"; do cp -- "$kernel/dtbo-${s% *}.img" "$work/dtbo-${s% *}.img"; done
    for f in "$work"/dtbo*.img; do
        "$ROOT/scripts/avb.sh" sign "$f" dtbo "$avb_dir/dtbo.toml" --fixed-size || fail "AVB signing of ${f##*/} failed."
    done
fi
# The Samsung/TWRP default keeps the original vbmeta and disables its verification.
# The image signatures are still verified locally, without claiming that the
# original descriptors match the new contents.
if [[ $avb_flags == 3 ]]; then
    "$ROOT/scripts/patch_vbmeta.sh" "$stock_vbmeta" "$work/vbmeta.img"
else
    (( ${#SHARED[@]} == 1 )) || ! $with_kernel ||
        fail "a signed vbmeta covers one DTBO; this ROM serves ${#SHARED[@]} models. Use --avb-flags 3."
    info 'Warning: experimental signed AVB mode; bootloader acceptance not validated.'
    vbargs=(--stock "$stock_vbmeta" --images "$images" --parts "${PARTS[*]}" --output "$work/vbmeta.img" --flags "$avb_flags")
    $with_kernel && vbargs+=(--boot "$work/boot.img" --dtbo "$work/dtbo.img")
    "$ROOT/scripts/avb.sh" vbmeta "${vbargs[@]}" || fail 'vbmeta build failed.'
fi
mkdir -p -- "$work/avb"
for p in "${PARTS[@]}"; do ln -sf -- "$(readlink -f -- "$images/$p.img")" "$work/avb/$p.img"; done
if $with_kernel; then ln -sf -- "$work/boot.img" "$work/avb/boot.img"; ln -sf -- "$work/dtbo.img" "$work/avb/dtbo.img"; fi
if [[ $avb_flags == 3 ]]; then
    "$ROOT/scripts/avb.sh" verify-images "$work/avb" || fail 'AVB footer check failed.'
else
    "$ROOT/scripts/avb.sh" verify "$work/vbmeta.img" "$work/avb" || fail 'AVB check failed.'
fi

# --- super.img (Odin) -----------------------------------------------------------------
build_super() {
    local -a args=(--metadata-size 65536 --super-name super --metadata-slots 2
        --device "super:$SUPER_SIZE" --group "$GROUP:$GROUP_SIZE" --sparse --output "$work/super.img")
    local p size total=0 group=$GROUP
    if $AB; then
        # Three metadata slots and the VIRTUAL_AB_DEVICE flag, as AOSP builds virtual A/B super.
        group="${GROUP}_a"
        args=(--metadata-size 65536 --super-name super --metadata-slots 3 --virtual-ab
            --device "super:$SUPER_SIZE" --group "${GROUP}_a:$GROUP_SIZE" --group "${GROUP}_b:$GROUP_SIZE"
            --sparse --output "$work/super.img")
    fi
    for p in "${PARTS[@]}"; do
        size=$(stat -c %s -- "$images/$p.img"); total=$((total + size))
        args+=(--partition "$p$SLOT:readonly:$size:$group" --image "$p$SLOT=$images/$p.img")
    done
    (( total <= GROUP_SIZE )) || fail "The partitions add up to $(hyos_human_bytes "$total"), above group $GROUP ($(hyos_human_bytes "$GROUP_SIZE"))."
    info "- super.img: ${#PARTS[@]} partitions, $(hyos_human_bytes "$total") of $(hyos_human_bytes "$GROUP_SIZE")"
    # lpmake's libsparse tries to open each image as sparse and warns "Invalid sparse
    # file format at header magic" for raw images (all of them here); the warning is
    # harmless and is filtered. Other errors stay visible.
    lpmake "${args[@]}" >/dev/null 2> >(grep -v 'Invalid sparse file format at header magic' >&2) ||
        fail 'lpmake failed.'
}

# --- Odin: AP_*.tar.md5 ------------------------------------------------------------------
build_odin() {
    local name="AP_HyOS990_${pkg_name}_$(date +%Y%m%d)" f
    [[ $format != odin-direct ]] || name="AP_HyOS990_${device}_$(date +%Y%m%d)"
    local -a members=()
    local -a files=(boot.img dtbo.img vbmeta.img)
    if (( ${#SHARED[@]} > 1 )) && [[ $format != odin-direct ]]; then
        # Download mode cannot choose by model; the embedded ZIP flashes the right DTBO.
        files=(boot.img vbmeta.img)
    fi
    if [[ $format == odin-direct ]]; then
        (( ${#SHARED[@]} == 1 )) || info "Warning: odin-direct carries only the DTBO of $device ($HYOS_DEV_MODEL); do not flash it on another model."
        build_super
        files+=(super.img)
    else
        bash "$ROOT/scripts/recovery_images.sh" "$recovery_zip" "$userdata_size" "$work"
        files+=(userdata.img cache.img)
        info '- AP for TWRP: USERDATA replaces the data; boot into recovery after flashing.'
    fi
    for f in "${files[@]}"; do
        [[ -f $work/$f ]] || continue
        hyos_progress "LZ4 $f" "$(stat -c %s -- "$work/$f")" read "$work/$f" -- \
            lz4 -q "$lz4_level" -B6 --content-size -f "$work/$f" "$work/$f.lz4"
        members+=("$f.lz4")
    done
    tar --format=gnu --owner=0 --group=0 -C "$work" -cf "$output/$name.tar" "${members[@]}"
    printf '%s  %s\n' "$(md5sum < "$output/$name.tar" | cut -c1-32)" "$name.tar" >> "$output/$name.tar"
    mv -- "$output/$name.tar" "$output/$name.tar.md5"
    info "- Odin: $output/$name.tar.md5 (slot AP)"
}

# --- Model check and DTBO choice (recovery and kernel ZIPs) ------------------------------
# model_check MESSAGE: edify that refuses any phone this package is not for, before any write.
model_check() {
    local s cond=''
    for s in "${SHARED[@]}"; do cond+="${cond:+ && }!is_substring(\"${s#* }\", getprop(\"ro.bootloader\"))"; done
    printf 'if %s then\n    abort("%s (ro.bootloader=" + getprop("ro.bootloader") + ").");\nendif;\n' "$cond" "$1"
}
# check_edify FILE: refuses a script the updater could not parse (its lexer: strings, words, operators
# and comments). A double quote inside a string of package.sh ended that string, and every recovery ZIP
# from 01/12 to 19/12/2026 was refused by the updater ("parse errors") before writing anything.
check_edify() {
    perl -0777 -ne '
        my $depth = 0; my $prev = "";
        until (/\G\z/gc) {
            next if /\G(?:\s+|#[^\n]*)/gc;
            my $t = /\G"(?:[^"\\\n]|\\.)*"/gc ? "word" : /\G[A-Za-z0-9_:\/.]+/gc ? "word"
                : /\G(?:&&|\|\||==|!=|[(),;+!])/gc ? $& : do { my $l = 1 + (substr($_, 0, pos // 0) =~ tr/\n//); die "line $l: invalid character\n" };
            my $w = $t eq "word" && $& !~ /^"/ ? $& : "";
            my $kw = $w =~ /^(?:if|then|else|endif)$/;
            if ($t eq "word" && !$kw && $prev eq "word") { my $l = 1 + (substr($_, 0, pos) =~ tr/\n//); die "line $l: missing operator (unescaped quote?)\n" }
            $depth++ if $t eq "("; $depth-- if $t eq ")";
            $prev = $kw ? $w : $t;
        }
        die "unbalanced parentheses\n" if $depth;
        my $s = s/"(?:[^"\\\n]|\\.)*"//gr; my $i = () = $s =~ /\bif\b/g; my $e = () = $s =~ /\bendif\b/g;
        die "unbalanced if/endif\n" if $i != $e;' "$1" || fail "invalid updater-script: $1"
}
# copy_dtbos DIRECTORY: dtbo.img, or dtbo_<device>.img for each model of a shared ROM.
copy_dtbos() {
    local s
    [[ -f $work/dtbo.img ]] || return 0
    if (( ${#SHARED[@]} == 1 )); then cp -- "$work/dtbo.img" "$1/dtbo.img"; return; fi
    cp -- "$work/dtbo.img" "$1/dtbo_$device.img"
    for s in "${SHARED[@]:1}"; do cp -- "$work/dtbo-${s% *}.img" "$1/dtbo_${s% *}.img"; done
}
# flash_dtbo: edify that flashes the DTBO of the phone's model (ro.bootloader).
flash_dtbo() {
    local s ends=''
    if (( ${#SHARED[@]} == 1 )); then
        printf 'assert(package_extract_file("dtbo.img", "/dev/block/by-name/dtbo"));\n'; return
    fi
    for s in "${SHARED[@]}"; do
        printf 'if is_substring("%s", getprop("ro.bootloader")) then\n    ui_print("DTBO of the SM-%s...");\n    assert(package_extract_file("dtbo_%s.img", "/dev/block/by-name/dtbo"));\nelse\n' \
            "${s#* }" "${s#* }" "${s% *}"
        ends+='endif;'$'\n'
    done
    printf '    abort("E1003: no DTBO for this model.");\n%s' "$ends"
}

# --- Recovery zip ------------------------------------------------------------------------
# transfer.list v4 of a full image: a single "new" command with all blocks.
transfer_list() { # transfer_list BLOCKS
    printf '4\n%s\n0\n0\nnew 2,0,%s\n' "$1" "$1"
}
build_zip() {
    local z="$work/zip" p size blocks name="HyOS990_${pkg_name}_$(date +%Y%m%d).zip"
    mkdir -p -- "$z/META-INF/com/google/android"
    # Build identity (version, timestamp) for scripts/ota_publish.sh, read from the system.img itself.
    if ! { dump.erofs --cat --path=/system/etc/hyos_build_info.txt "$images/system.img" > "$z/hyos_build_info.txt" 2>/dev/null \
            && grep -q '^timestamp=[0-9]\+$' "$z/hyos_build_info.txt"; }; then
        rm -f -- "$z/hyos_build_info.txt"
        info '- Warning: system.img without hyos_build_info.txt; the ZIP cannot be published as an OTA.'
    fi
    install -m 0755 -- "$(command -v updater)" "$z/META-INF/com/google/android/update-binary"
    {
        printf '# Removes all dynamic partitions and recreates the HyOS990 ones (full install)\nremove_all_groups\n'
        if $AB; then
            # Virtual A/B: slot _a holds the system, group _b stays empty for the update snapshots.
            printf 'add_group %s %s\nadd_group %s %s\n' "${GROUP}_a" "$GROUP_SIZE" "${GROUP}_b" "$GROUP_SIZE"
            for p in "${PARTS[@]}"; do printf 'add %s %s\n' "$p$SLOT" "${GROUP}_a"; done
        else
            printf 'add_group %s %s\n' "$GROUP" "$GROUP_SIZE"
            for p in "${PARTS[@]}"; do printf 'add %s %s\n' "$p" "$GROUP"; done
        fi
        for p in "${PARTS[@]}"; do printf 'resize %s %s\n' "$p$SLOT" "$(( ($(stat -c %s -- "$images/$p.img") + 4095) / 4096 * 4096 ))"; done
    } > "$z/dynamic_partitions_op_list"
    for p in "${PARTS[@]}"; do
        size=$(stat -c %s -- "$images/$p.img"); blocks=$(( (size + 4095) / 4096 ))
        (( size % 4096 == 0 )) || fail "$p.img is not a multiple of 4096 bytes."
        transfer_list "$blocks" > "$z/$p.transfer.list"
        : > "$z/$p.patch.dat"
        hyos_progress "brotli $p" "$size" read "$images/$p.img" -- \
            brotli -q "$br_level" -c "$images/$p.img" > "$z/$p.new.dat.br"
    done
    for f in boot.img vbmeta.img; do [[ -f $work/$f ]] && cp -- "$work/$f" "$z/$f"; done
    copy_dtbos "$z"
    # Kernel slots (platforms/exynos990/port/system/Kernel slots for the ShitBootloader, scripts/kernel_slot.sh): the boot
    # partition gets the ShitBootloader loader, and the real kernel of slot _a goes to CACHE (read on
    # the first boot) and to prism when it is already the hyos_rescue ext4 (the system copies it there
    # at boot otherwise). The images must be the ones inside this system.img (boot_slot.img, and
    # loader.img, which the system installs in boot by itself after a confirmed boot since 0.2.5).
    # Boot splash (platforms/exynos990/port/vendor/HyperOS splash logo, docs/splash-logo.md): the tool and
    # logo.jpg of this vendor; the installer edits the phone's own up_param with them (logo.jpg replaced,
    # the unlocked bootloader warning screens removed, the first original kept in prism or CACHE).
    splash=false
    if [[ -x $port/fs/vendor/bin/hyos_up_param && -s $port/fs/vendor/etc/hyos990/splash/logo.jpg ]]; then
        cp -- "$port/fs/vendor/bin/hyos_up_param" "$z/hyos_up_param"
        cp -- "$port/fs/vendor/etc/hyos990/splash/logo.jpg" "$z/splash_logo.jpg"
        splash=true
        info "- up_param: HyperOS boot splash"
    fi
    kslot=false
    if $with_kernel && [[ -s $port/fs/system/system/etc/hyos990/boot_slot.img ]]; then
        [[ -f $output/kernel-slot/loader.img ]] && cmp -s -- "$output/kernel-slot/boot_slot.img" "$port/fs/system/system/etc/hyos990/boot_slot.img" &&
            { [[ ! -s $port/fs/system/system/etc/hyos990/loader.img ]] || cmp -s -- "$output/kernel-slot/loader.img" "$port/fs/system/system/etc/hyos990/loader.img"; } ||
            fail "kernel slot images in $output/kernel-slot do not match the port; redo the images stage."
        cp -- "$output/kernel-slot/loader.img" "$z/boot.img"
        cp -- "$output/kernel-slot/boot_slot.img" "$z/boot_slot.img"
        kslot=true
        info "- boot: ShitBootloader loader, kernel slot image for CACHE and prism"
    fi
    {
        printf 'ui_print(" ");\nui_print("HyOS990 for the %s (%s)");\nui_print(" ");\n' "$dev_names" "$model"
        model_check "This package is for the $dev_names"
        # Result for the Updater (port/product/ROM updater): it reads /cache/recovery/last_status
        # after the reboot (INSTALL_SUCCESS, INSTALL_ERROR...), which the Xiaomi recovery writes and
        # TWRP does not. Error at the start, success only at the end, like ShitStockMod's fota.status.
        last_status() { printf 'run_program("/sbin/sh", "-c", "mount /cache 2>/dev/null; mkdir -p /cache/recovery && echo %s > /cache/recovery/last_status; exit 0");\n' "$1"; }
        last_status INSTALL_ERROR
        if $AB; then
            # The op_list and map_partition() already carry the _a suffix. The AOSP updater appends
            # ro.boot.slot_suffix when it is set, which created system_a_a etc. and a bootloop on
            # 29/11/2026 (OrangeFox_y2s set the property for its metadata decryption). Refuse
            # before touching super.
            printf 'if getprop("ro.boot.slot_suffix") != "" then\n    abort("E1002: the recovery sets ro.boot.slot_suffix=" + getprop("ro.boot.slot_suffix") + "; the partitions would get a double suffix. Update the recovery or run: resetprop --delete ro.boot.slot_suffix");\nendif;\n'
        fi
        printf 'ui_print("Recreating the dynamic partitions...");\nassert(update_dynamic_partitions(package_extract_file("dynamic_partitions_op_list")));\n'
        if $AB; then
            # Full install: a stale slot _b or snapshot state would point at partitions that no
            # longer exist. Zeroed bootloader_control (misc 2048) and virtual A/B message (misc
            # 32768) are recreated by the kernel with slot _a and by libsnapshot.
            printf 'ui_print("Resetting the A/B slot to _a...");\n'
            printf 'assert(run_program("/sbin/sh", "-c", "dd if=/dev/zero of=/dev/block/by-name/misc bs=1 seek=2048 count=32 conv=notrunc && dd if=/dev/zero of=/dev/block/by-name/misc bs=1 seek=32768 count=64 conv=notrunc") == 0);\n'
            printf 'run_program("/sbin/sh", "-c", "mount /metadata 2>/dev/null; rm -rf /metadata/ota; exit 0");\n'
        fi
        for p in "${PARTS[@]}"; do
            printf 'ui_print("Flashing %s...");\nblock_image_update(map_partition("%s"), package_extract_file("%s.transfer.list"), "%s.new.dat.br", "%s.patch.dat") ||\n    abort("E1001: failed to flash %s.");\n' "$p" "$p$SLOT" "$p" "$p" "$p" "$p"
        done
        printf 'ui_print("Flashing vbmeta (flags=%s)...");\nassert(package_extract_file("vbmeta.img", "/dev/block/by-name/vbmeta"));\n' "$avb_flags"
        if [[ -f $z/boot.img ]]; then
            printf 'ui_print("Flashing boot and dtbo...");\nassert(package_extract_file("boot.img", "/dev/block/by-name/boot"));\n'
            flash_dtbo
            if $kslot; then
                printf 'ui_print("Installing the kernel of slot _a for the ShitBootloader...");\n'
                printf 'run_program("/sbin/sh", "-c", "mount /cache 2>/dev/null; mkdir -p /cache/shitbootloader; exit 0");\n'
                printf 'assert(package_extract_file("boot_slot.img", "/cache/shitbootloader/boot_a.img"));\n'
                printf 'run_program("/sbin/sh", "-c", "l=$(dd if=/dev/block/by-name/%s bs=1 skip=1144 count=11 2>/dev/null); [ x$l = xhyos_rescue ] || exit 0; mkdir -p /tmp/hyos_prism && mount -t ext4 /dev/block/by-name/%s /tmp/hyos_prism || exit 0; mkdir -p /tmp/hyos_prism/hyos990-boot && cp /cache/shitbootloader/boot_a.img /tmp/hyos_prism/hyos990-boot/boot_a.img; rm -f /tmp/hyos_prism/hyos990-boot/boot_b.img; sync; umount /tmp/hyos_prism; exit 0");\n' "${HYOS_PLAT_RESCUE_PARTITION:?RESCUE_PARTITION missing from platform.conf}" "$HYOS_PLAT_RESCUE_PARTITION"
            fi
        else
            printf 'ui_print("Package without kernel (--no-kernel): boot and dtbo not flashed.");\n'
        fi
        if $splash; then
            # A failure never stops the installation: the system writes the splash at boot (hyos_splash).
            printf 'ui_print("Writing the boot splash to up_param...");\n'
            printf 'package_extract_file("hyos_up_param", "/tmp/hyos_up_param");\npackage_extract_file("splash_logo.jpg", "/tmp/splash_logo.jpg");\n'
            printf 'if run_program("/sbin/sh", "-c", "chmod 0755 /tmp/hyos_up_param || exit 1; mount /cache 2>/dev/null; b=/cache/hyos990/up_param_orig.bin; l=$(dd if=/dev/block/by-name/%s bs=1 skip=1144 count=11 2>/dev/null); if [ x$l = xhyos_rescue ] && mkdir -p /tmp/hyos_prism && mount -t ext4 /dev/block/by-name/%s /tmp/hyos_prism; then mkdir -p /tmp/hyos_prism/hyos990-boot && b=/tmp/hyos_prism/hyos990-boot/up_param_orig.bin; else mkdir -p /cache/hyos990; fi; /tmp/hyos_up_param apply /dev/block/by-name/up_param --set logo.jpg=/tmp/splash_logo.jpg --remove svb_orange.jpg --remove booting_warning.jpg --backup $b; r=$?; sync; umount /tmp/hyos_prism 2>/dev/null; exit $r") == "0" then\n    ui_print("Boot splash written; the original up_param is kept.");\nelse\n    ui_print("Boot splash not written here: the system writes it at boot.");\nendif;\n' \
                "${HYOS_PLAT_RESCUE_PARTITION:?RESCUE_PARTITION missing from platform.conf}" "$HYOS_PLAT_RESCUE_PARTITION"
        fi
        last_status INSTALL_SUCCESS
        printf 'set_progress(1.000000);\nui_print("Done.");\n'
    } > "$z/META-INF/com/google/android/updater-script"
    check_edify "$z/META-INF/com/google/android/updater-script"
    rm -f -- "$output/$name"
    (cd -- "$z" && zip -q -0 -r "$output/$name" META-INF dynamic_partitions_op_list ./*.transfer.list ./*.patch.dat ./*.new.dat.br $(ls *.img 2>/dev/null) $(ls hyos_build_info.txt 2>/dev/null) $(ls hyos_up_param splash_logo.jpg 2>/dev/null))
    info "- Recovery zip: $output/$name"
    made+=("$output/$name")
    recovery_zip="$output/$name"
}
# Kernel-only zip: boot and the DTBO of the model (one or several, see SHARED).
build_kernel_zip() {
    local z="$work/kzip" name="HyOS990_kernel_${pkg_name}_$(date +%Y%m%d).zip"
    [[ -f $work/boot.img ]] || fail 'boot.img missing for the kernel ZIP.'
    mkdir -p -- "$z/META-INF/com/google/android"
    install -m 0755 -- "$(command -v updater)" "$z/META-INF/com/google/android/update-binary"
    cp -- "$work/boot.img" "$z/boot.img"
    copy_dtbos "$z"
    {
        printf '# HyOS990: installation restricted to the models of devices/%s/device.conf.\n' "$device"
        model_check "This kernel is for the $dev_names"
        printf 'ui_print("HyOS990 kernel for the %s (%s)");\n' "$dev_names" "$model"
        printf 'assert(package_extract_file("boot.img", "/dev/block/by-name/boot"));\n'
        flash_dtbo
    } > "$z/META-INF/com/google/android/updater-script"
    check_edify "$z/META-INF/com/google/android/updater-script"
    rm -f -- "$output/$name"
    (cd -- "$z" && zip -q -r "$output/$name" META-INF ./*.img)
    info "- Kernel zip: $output/$name"
    made+=("$output/$name")
}

if [[ $format == kernel ]]; then
    build_kernel_zip
elif [[ $format == odin-direct ]]; then
    build_odin
else
    build_zip
    [[ $format == zip ]] || build_odin
    if $with_kernel && [[ $format == all || $format == zip ]]; then
        build_kernel_zip
    fi
fi
if [[ $format == kernel ]]; then
    (cd -- "$output" && sha256sum -- HyOS990_kernel_*.zip > SHA256SUMS-kernel)
else
    ( cd -- "$output" && sha256sum -- *.tar.md5 *.zip 2>/dev/null > SHA256SUMS || true )
fi
# Under WSL the installation ZIPs also go to the Windows folder (scripts/windows_share.sh, docs/windows-wsl2.md).
if (( ${#made[@]} )); then
    hyos_windows_publish "packages/$device" "${made[@]}" || info "Warning: the ZIPs were not copied to the Windows folder."
fi
rm -rf -- "$work"
info "Packages in $output"
printf '%s\n' "$output"
