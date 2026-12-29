#!/usr/bin/env bash
# HyOS990: virtual A/B OTA (payload.bin + payload_properties.txt, packed in an A/B OTA ZIP for the
# HyperOS Updater) from the images of the images stage, for update_engine. By At30c, GPL-3.0-or-later.
#
# It covers the dynamic partitions of super only (the boot/dtbo kernel is not A/B on this
# device). The group is the factory layout of scripts/package.sh (group_basic, slots _a/_b).
# The payload is signed with the private release key HYOS_KEYS_DIR/releasekey.pk8 when present
# (scripts/release_keys.sh), otherwise security/aosp_testkey (HYOS_OTA_KEY=<.pk8|.pem> overrides); the
# device must carry that certificate in /system/etc/security/otacerts.zip
# (port/system/OTA payload certificate).
#
# payload_properties.txt follows AOSP brillo_update_payload: FILE_HASH/FILE_SIZE of the whole
# payload, METADATA_HASH/METADATA_SIZE of the header plus manifest (without the metadata
# signature). update_engine_client takes those four lines as --headers (one per line).
#
# Virtual A/B compression (VABC, lz4 COW) is the default, as the device declares
# (ro.virtual_ab.compression.enabled); on 29/11/2026 a legacy (--no-vabc) payload was refused by
# libsnapshot ("Using legacy Virtual A/B (dm-snapshot)", "Cannot create update snapshots").
#
# Incremental (--base DIR, 29/11/2026): DIR holds the images of the published build the delta starts
# from (out/ota/base/<version>/, saved by scripts/ota_publish.sh upload) and base.txt with its
# version= and timestamp=. The delta covers the partitions whose base image exists, except
# HYOS_OTA_DELTA_FULL (default system_dlkm: ext4, the device rewrites a few metadata bytes, so its
# source hash never matches), which go full inside the same payload (payload_packer patch 0002).
# Output next to the full package: HyOS990_<device>_<version>_from_<base>_ota.zip and
# ota_info_from_<base>.txt.
# --delta-only (24/12/2026): only the incremental, next to a full package of the same images already in the
# output directory (its origin.txt hashes are checked); nothing else there is deleted or rewritten, so one
# full package gets incrementals from several bases (the published release and the developer's build).
# A base with release=no in base.txt (scripts/ota_base.sh --zip, 29/12/2026: a build that was never
# published) gives an incremental marked base_release=no, which scripts/ota_publish.sh never publishes.
#
# Usage: bash scripts/ota_payload.sh [DEVICE] [--images DIR] [--output DIR] [--no-vabc]
#            [--method xz|zstd|bz2] [--base DIR [--delta-only]]
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"
source "$root/scripts/device.sh"
source "$root/scripts/windows_share.sh"
device=y2s images='' out_dir='' vabc=1 method=xz base_dir='' delta_only=0
while (( $# )); do
    case $1 in
        [a-z0-9]*) device=$1; shift ;;
        --images|--output|--method|--base|--vendor-base)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in
                --images) images=$2 ;; --output) out_dir=$2 ;; --method) method=$2 ;; --base) base_dir=$2 ;;
                # Accepted for older command lines; lineage is the only vendor base since 29/11/2026.
                --vendor-base) [[ $2 == lineage ]] || { echo 'Error: only --vendor-base lineage exists.' >&2; exit 2; } ;;
            esac
            shift 2 ;;
        --vabc) vabc=1; shift ;;
        --no-vabc) vabc=0; shift ;;
        --delta-only) delta_only=1; shift ;;
        --help|-h) sed -n '31,32p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
suffix=-lineage vendor_base=lineage
hyos_check_dependencies ota-payload
images=$(readlink -m -- "${images:-$HYOS_OUT_DIR/images/$device$suffix}")
out_dir=$(readlink -m -- "${out_dir:-$HYOS_OUT_DIR/ota/$device$suffix}")
if [[ -z ${HYOS_OTA_KEY:-} && -f $HYOS_KEYS_DIR/releasekey.pk8 ]]; then
    key="$HYOS_KEYS_DIR/releasekey.pk8"   # private release key (scripts/release_keys.sh)
else
    key=${HYOS_OTA_KEY:-$root/security/aosp_testkey.pk8}
    [[ -n ${HYOS_OTA_KEY:-} ]] || echo "Warning: signing with the PUBLIC AOSP test key (no $HYOS_KEYS_DIR/releasekey.pk8)." >&2
fi
[[ -f $key ]] || { echo "Error: signing key missing: $key" >&2; exit 1; }
packer="$HYOS_TOOLS_DIR/ota/bin/payload_packer"
[[ -x $packer ]] || bash "$root/scripts/payload_packer.sh"

# Super layout and partitions of the device (device.conf), as in scripts/package.sh.
hyos_load_device "$device" || exit 1
GROUP=$HYOS_DEV_SUPER_GROUP GROUP_SIZE=$HYOS_DEV_SUPER_GROUP_SIZE
read -r -a parts <<< "$HYOS_DEV_PARTITIONS"
read -r -a delta_full <<< "${HYOS_OTA_DELTA_FULL:-system_dlkm}"
mkdir -p -- "$out_dir"
exec 9> "$out_dir/.ota.lock"
flock -n 9 || { echo "Error: another OTA payload run is using $out_dir." >&2; exit 1; }
work=$(mktemp -d "$out_dir/.work.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
b64() { openssl dgst -sha256 -binary | base64 -w0; }

# raw_images SOURCE DEST [EXCLUDED...]: raw (non-sparse) copies or links of the partitions in DEST.
raw_images() {
    local src=$1 dst=$2 p skip x total=0; shift 2
    mkdir -p -- "$dst"
    for p in "${parts[@]}"; do
        skip=false; for x in "$@"; do [[ $p != "$x" ]] || skip=true; done
        $skip && continue
        [[ -f $src/$p.img ]] || { echo "Error: image missing: $src/$p.img" >&2; exit 1; }
        # Sparse images become raw: update_engine writes the raw partition contents.
        if file -b -- "$src/$p.img" | grep -q 'Android sparse image'; then
            simg2img "$src/$p.img" "$dst/$p.img"
        else
            ln -s -- "$(readlink -f -- "$src/$p.img")" "$dst/$p.img"
        fi
        total=$(( total + $(stat -L -c %s -- "$dst/$p.img") ))
    done
    printf '%s' "$total"
}
total=$(raw_images "$images" "$work/target")
(( total <= GROUP_SIZE )) || { echo "Error: the partitions ($total bytes) exceed $GROUP ($GROUP_SIZE)." >&2; exit 1; }

# Manifest timestamp and SPL from the port that produced these images: update_engine compares
# max_timestamp with the running ro.build.date.utc (older = downgrade, refused unless allowed)
# and the SPL with ro.build.version.security_patch (older = SPL downgrade, needs a data wipe).
port_fs="$HYOS_OUT_DIR/port/$device$suffix/fs"
max_ts=$(cat -- "$port_fs"/*/build.prop "$port_fs"/*/etc/build.prop "$port_fs"/system/system/build.prop 2>/dev/null \
    | sed -n 's/^ro\.build\.date\.utc=\([0-9]*\)$/\1/p' | sort -n | tail -1)
spl=$(sed -n 's/^ro\.build\.version\.security_patch=//p' "$port_fs/system/system/build.prop" 2>/dev/null | tail -1)
[[ $max_ts =~ ^[0-9]+$ ]] || { echo "Error: ro.build.date.utc not found under $port_fs." >&2; exit 1; }
[[ $spl =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] || { echo "Error: ro.build.version.security_patch not found under $port_fs." >&2; exit 1; }
info="$port_fs/system/system/etc/hyos_build_info.txt"
[[ -f $info ]] || { echo "Error: $info missing (system/ROM identification module)." >&2; exit 1; }
version=$(sed -n 's/^version=//p' "$info"); ts=$(sed -n 's/^timestamp=//p' "$info")
info_device=$(sed -n 's/^device=//p' "$info")
[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $ts =~ ^[0-9]+$ && $info_device == "$device" ]] || \
    { echo "Error: unexpected $info for $device." >&2; exit 1; }
# Release images use the default compression: --fast (lz4) images are bigger and break the next incremental.
if [[ $(cat -- "$images/compression" 2>/dev/null || true) == lz4 && -z ${HYOS_OTA_ALLOW_FAST:-} ]]; then
    echo "Error: $images was built with --fast; rebuild the images without it (HYOS_OTA_ALLOW_FAST=1 for tests)." >&2; exit 1
fi
# The images must be the ones of this port (same build stamp inside system.img).
img_ts=$(dump.erofs --cat --path=/system/etc/hyos_build_info.txt "$images/system.img" 2>/dev/null | sed -n 's/^timestamp=//p')
[[ -z $img_ts || $img_ts == "$ts" ]] || { echo "Error: $images/system.img ($img_ts) is not the build of $port_fs ($ts)." >&2; exit 1; }

if [[ -n $base_dir ]]; then
    base_dir=$(readlink -m -- "$base_dir")
    [[ -f $base_dir/base.txt ]] || { echo "Error: $base_dir/base.txt missing (version= and timestamp= of the base)." >&2; exit 1; }
    base_version=$(sed -n 's/^version=//p' "$base_dir/base.txt"); base_ts=$(sed -n 's/^timestamp=//p' "$base_dir/base.txt")
    base_release=$(sed -n 's/^release=//p' "$base_dir/base.txt")
    [[ $base_version =~ ^[0-9]+\.[0-9]+\.[0-9]+$ && $base_ts =~ ^[0-9]+$ ]] || { echo "Error: invalid $base_dir/base.txt." >&2; exit 1; }
    (( base_ts < ts )) || { echo "Error: the base ($base_ts) is not older than this build ($ts)." >&2; exit 1; }
    [[ ! -f $base_dir/SHA256SUMS ]] || (cd -- "$base_dir" && sha256sum --quiet -c SHA256SUMS) || \
        { echo "Error: the base images in $base_dir do not match their SHA256SUMS." >&2; exit 1; }
    # Same EROFS compression on both sides (scripts/images.sh writes it): lz4 images (--fast) against an
    # lz4hc base made every compressed block differ and the 0.3.1 incremental nearly a full image.
    base_comp=$(cat -- "$base_dir/compression" 2>/dev/null || true)
    img_comp=$(cat -- "$images/compression" 2>/dev/null || true)
    if [[ -n $base_comp && -n $img_comp && $base_comp != "$img_comp" ]]; then
        echo "Error: the base images use $base_comp and these use $img_comp (rebuild the images without --fast)." >&2; exit 1
    fi
    raw_images "$base_dir" "$work/source" "${delta_full[@]}" > /dev/null
fi

# Kernel slots (platforms/exynos990/port/system/Kernel slots for the ShitBootloader): the new system copies its kernel
# image to prism in the postinstall step, so the loader kexecs the right kernel after the reboot.
postinstall_args=()
slot_img=$port_fs/system/system/etc/hyos990/boot_slot.img slot_sh=$port_fs/system/system/bin/hyos_kernel_slot
# A built slot image without an executable script is an error, not a silent skip: the 0.4.4 OTA of
# 25/12/2026 came out without its postinstall because the script had lost its mode in Git.
if [[ -s $slot_img && ! ( -f $slot_sh && -x $slot_sh ) ]]; then
    echo "Error: $slot_img is built but $slot_sh is missing or not executable (the OTA would have no postinstall)." >&2; exit 1
fi
if [[ -x $slot_sh && -s $slot_img ]]; then
    dump.erofs --cat --path=/system/bin/hyos_kernel_slot "$images/system.img" > /dev/null 2>&1 ||
        { echo "Error: $images/system.img has no /system/bin/hyos_kernel_slot." >&2; exit 1; }
    postinstall_args=(--postinstall system:system/bin/hyos_kernel_slot:erofs)
    echo "- postinstall: system/bin/hyos_kernel_slot (kernel slot to prism)" >&2
fi

# make_payload NAME [packer options...]: signed payload and properties in $work/NAME/.
make_payload() {
    local name=$1 dir="$work/$1" manifest_size metadata_size; shift
    mkdir -p -- "$dir/tmp"
    local args=(--target-dir "$work/target" --partitions "$(IFS=,; echo "${parts[*]}")" --method "$method"
        --group-name "$GROUP" --group-size "$GROUP_SIZE" --signing-key "$key" --skip-properties
        --max-timestamp "$max_ts" --security-patch-level "$spl" --output "$dir/payload.bin" "$@")
    (( vabc )) || args+=(--no-vabc)
    args+=("${postinstall_args[@]}")
    # The generator keeps every compressed chunk in a temporary directory (several GB); /tmp is a
    # small tmpfs here, so the temporaries stay in the work directory under out/.
    TMPDIR="$dir/tmp" "$packer" "${args[@]}"
    rm -rf -- "$dir/tmp"
    # Properties as brillo_update_payload: the metadata is the 24-byte header plus the manifest.
    manifest_size=$(od -An -tu8 --endian=big -j 12 -N 8 -- "$dir/payload.bin" | tr -d ' ')
    metadata_size=$(( 24 + manifest_size ))
    {
        printf 'FILE_HASH=%s\n' "$(b64 < "$dir/payload.bin")"
        printf 'FILE_SIZE=%s\n' "$(stat -c %s -- "$dir/payload.bin")"
        printf 'METADATA_HASH=%s\n' "$(head -c "$metadata_size" -- "$dir/payload.bin" | b64)"
        printf 'METADATA_SIZE=%s\n' "$metadata_size"
    } > "$dir/payload_properties.txt"
}

# pack NAME ZIP_NAME INFO_NAME [PRE_BUILD]: A/B OTA package for the HyperOS Updater
# (port/product/ROM updater, abupdate.UpdateEngineClient): a ZIP with payload.bin stored (no
# compression), so update_engine reads it at an offset of the downloaded file
# (UpdateEngine.applyPayload(AssetFileDescriptor, headers)), plus payload_properties.txt, the
# build's hyos_build_info.txt (version and timestamp read by scripts/ota_publish.sh) and AOSP-style
# META-INF/com/android/metadata (pre-build for an incremental). payload.bin is moved into the ZIP;
# for update_engine_client use --offset/--size from the info file.
pack() {
    local name=$1 zip_name=$2 info_name=$3 pre=${4:-} dir="$work/$1"
    local local_header name_len extra_len offset file_hash file_size
    mkdir -p -- "$dir/zip/META-INF/com/android"
    cp -- "$dir/payload_properties.txt" "$info" "$dir/zip/"
    {
        printf 'ota-type=AB\nota-required-cache=0\npost-build-incremental=%s\npost-timestamp=%s\npre-device=%s\n' \
            "$version" "$ts" "$device"
        [[ -z $pre ]] || printf 'pre-build-incremental=%s\n' "$pre"
    } > "$dir/zip/META-INF/com/android/metadata"
    # Small entries first: the Updater reads them with a ZipInputStream (UpdateEngineClient
    # .readFileFromZip), which walks the archive in order; behind payload.bin it had to read the
    # whole 5.8 GB first (29/11/2026).
    (cd -- "$dir/zip" && zip -q -0 -X -r ../ota.zip payload_properties.txt hyos_build_info.txt META-INF)
    (cd -- "$dir" && zip -q -0 -X -m ota.zip payload.bin)
    # Offset of the payload data: local header offset + 30 + name length + extra length.
    local_header=$(unzip -Z -v -- "$dir/ota.zip" payload.bin | \
        sed -n 's/.*offset of local header from start of archive: *\([0-9]*\).*/\1/p')
    [[ $local_header =~ ^[0-9]+$ ]] || { echo 'Error: payload.bin not found in the OTA ZIP.' >&2; exit 1; }
    unzip -Z -v -- "$dir/ota.zip" payload.bin | grep -q 'compression method: *none (stored)' || \
        { echo 'Error: payload.bin is not stored in the OTA ZIP.' >&2; exit 1; }
    name_len=$(od -An -tu2 -j $(( local_header + 26 )) -N 2 -- "$dir/ota.zip" | tr -d ' ')
    extra_len=$(od -An -tu2 -j $(( local_header + 28 )) -N 2 -- "$dir/ota.zip" | tr -d ' ')
    offset=$(( local_header + 30 + name_len + extra_len ))
    file_hash=$(sed -n 's/^FILE_HASH=//p' "$dir/payload_properties.txt")
    file_size=$(sed -n 's/^FILE_SIZE=//p' "$dir/payload_properties.txt")
    # The bytes at that offset must be the payload itself (CrAU magic and FILE_HASH).
    [[ $(head -c $(( offset + 4 )) -- "$dir/ota.zip" | tail -c 4) == CrAU ]] || \
        { echo 'Error: no payload magic at the computed offset.' >&2; exit 1; }
    [[ $(tail -c +$(( offset + 1 )) -- "$dir/ota.zip" | head -c "$file_size" | b64) == "$file_hash" ]] || \
        { echo 'Error: the payload inside the OTA ZIP does not match FILE_HASH.' >&2; exit 1; }
    mv -f -- "$dir/ota.zip" "$out_dir/$zip_name"
    {
        printf 'zip=%s\nversion=%s\ntimestamp=%s\noffset=%s\nsize=%s\n' "$zip_name" "$version" "$ts" "$offset" "$file_size"
        [[ -z $pre ]] || printf 'base_version=%s\nbase_timestamp=%s\n' "$base_version" "$base_ts"
        [[ -z $pre || ${base_release:-} != no ]] || printf 'base_release=no\n'
        cat -- "$dir/payload_properties.txt"
    } > "$out_dir/$info_name"
    echo "OTA package: $out_dir/$zip_name (payload at offset $offset)"
    cat -- "$out_dir/$info_name"
}

# --delta-only: the incremental alone, for the full package already in out_dir (same images).
if (( delta_only )); then
    [[ -n $base_dir ]] || { echo 'Error: --delta-only needs --base.' >&2; exit 2; }
    [[ -f $out_dir/HyOS990_${device}_${version}_ota.zip && -f $out_dir/origin.txt ]] || \
        { echo "Error: no full $version package in $out_dir (run once without --delta-only)." >&2; exit 1; }
    (cd -- "$images" && grep -E '^[0-9a-f]{64}  [a-z_]+\.img$' "$out_dir/origin.txt" | sha256sum --quiet -c -) || \
        { echo "Error: the images changed since the full package in $out_dir was made." >&2; exit 1; }
    rm -f -- "$out_dir/HyOS990_${device}_${version}_from_${base_version}_ota.zip" "$out_dir/ota_info_from_${base_version}.txt"
    make_payload delta --delta --source-dir "$work/source"
    pack delta "HyOS990_${device}_${version}_from_${base_version}_ota.zip" "ota_info_from_${base_version}.txt" "$base_version"
    hyos_windows_publish "ota/$device" "$out_dir/HyOS990_${device}_${version}_from_${base_version}_ota.zip" ||
        echo "Warning: the OTA package was not copied to the Windows folder." >&2
    exit 0
fi

# Old outputs of this device; the full package and its info keep their historical names.
rm -f -- "$out_dir/payload.bin" "$out_dir"/HyOS990_*_ota.zip "$out_dir"/ota_info_from_*.txt
make_payload full
pack full "HyOS990_${device}_${version}_ota.zip" ota_info.txt
cp -- "$work/full/payload_properties.txt" "$out_dir/payload_properties.txt"
if [[ -n $base_dir ]]; then
    make_payload delta --delta --source-dir "$work/source"
    pack delta "HyOS990_${device}_${version}_from_${base_version}_ota.zip" "ota_info_from_${base_version}.txt" "$base_version"
fi
{
    printf 'device=%s\nvendor_base=%s\nimages=%s\nvabc=%s\nmethod=%s\nkey=%s\nmax_timestamp=%s\nsecurity_patch_level=%s\n' \
        "$device" "$vendor_base" "$images" "$vabc" "$method" "${key##*/}" "$max_ts" "$spl"
    [[ -z $base_dir ]] || printf 'base=%s\nbase_version=%s\nbase_timestamp=%s\ndelta_full=%s\n' \
        "$base_dir" "$base_version" "$base_ts" "${delta_full[*]}"
    [[ -z $base_dir || ${base_release:-} != no ]] || printf 'base_release=no\n'
    (cd -- "$images" && sha256sum -- "${parts[@]/%/.img}")
} > "$out_dir/origin.txt"
# Under WSL the OTA packages also go to the Windows folder (scripts/windows_share.sh, docs/windows-wsl2.md).
published=("$out_dir/HyOS990_${device}_${version}_ota.zip")
[[ -z $base_dir ]] || published+=("$out_dir/HyOS990_${device}_${version}_from_${base_version}_ota.zip")
hyos_windows_publish "ota/$device" "${published[@]}" || echo "Warning: the OTA packages were not copied to the Windows folder." >&2
