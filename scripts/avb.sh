#!/usr/bin/env bash
# HyOS990: AVB (Android Verified Boot) with the project key, without Python, using
# avbroot (chenxiaolong/avbroot, GPL-3.0-only; scripts/dependencies.sh, group 9).
#   sign    signed AVB footer on an image: the original is re-signed (repack); a
#           rebuilt one gets hash tree, FEC and descriptors from the description of the
#           original image of the same partition (pack). Boot and dtbo: fixed size.
#   vbmeta  signed main vbmeta, based on the factory one: keeps the bootloader
#           descriptors and the unchanged chains, replaces the trees with those of the
#           HyOS990 images and chains boot and dtbo to the project key.
#   verify  recursive check (signatures, hashes, trees and FEC) with the key.
# The AVB key is the private release key HYOS_KEYS_DIR/avb.pem when present (scripts/release_keys.sh),
# otherwise the AOSP test key (security/avb/testkey_rsa4096.pem; the AVB format requires
# exponent 65537, and the APK platform key uses exponent 3). HYOS_AVB_KEY overrides it.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
source "$ROOT/scripts/dependencies.sh"

if [[ -z ${HYOS_AVB_KEY:-} && -f $HYOS_KEYS_DIR/avb.pem ]]; then
    KEY_SRC="$HYOS_KEYS_DIR/avb.pem"   # private release key (scripts/release_keys.sh)
else
    KEY_SRC=${HYOS_AVB_KEY:-"$ROOT/security/avb/testkey_rsa4096.pem"}
fi
KEY_DIR="$HYOS_TOOLS_DIR/avb/keys"
# Temporary directories deleted on exit, including when fail() ends the script.
AVB_TMPS=()
trap 'rm -rf -- "${AVB_TMPS[@]}"' EXIT
ALGORITHM=Sha256Rsa4096
# Rollback location of the boot chain (Samsung uses 0, 6, 7, 12 and 13; 1 is free).
BOOT_ROLLBACK_LOCATION=1
CHAIN_RESERVED=$(printf '0%.0s' {1..120})

help() {
    cat <<'EOF'
Usage: scripts/avb.sh sign IMAGE PARTITION TEMPLATE [--fixed-size]
       scripts/avb.sh vbmeta --stock VBMETA --images DIR --parts "p1 p2 ..." --output FILE
                             [--boot BOOT.img] [--dtbo DTBO.img] [--flags N]
       scripts/avb.sh verify VBMETA IMAGES_DIR [FACTORY_PACKAGE]
       scripts/avb.sh verify-images IMAGES_DIR
       scripts/avb.sh key | pubkey | key-id

sign     Replaces IMAGE with the version with a signed AVB footer. If IMAGE already has a
         footer (original image), it is re-signed; if it is raw, it gets a hash tree (or hash),
         FEC and descriptors copied from TEMPLATE: the original image of the same partition
         or its AVB metadata as TOML (config/avb/ of the extraction; the extractor deletes
         the original images).
         --fixed-size keeps the TEMPLATE size (boot and dtbo fill the whole partition);
         without it, the image gets the smallest possible size.
vbmeta   Builds the signed vbmeta. --boot/--dtbo: HyOS990 boot and dtbo chained to the
         project key; without them, the factory descriptors stay (device with factory boot
         and dtbo). --flags: 0 = verification enabled (default), 3 = disabled.
verify   Checks the vbmeta and the <partition>.img images of IMAGES_DIR with the key;
         FACTORY_PACKAGE (optional: directory with AP/, BL/ and CSC/ of a Samsung package)
         provides the referenced factory partitions (recovery, prism, optics and the
         bootloader ones) for the recursive check of the whole chain. The extractor does not
         keep the package; without it, only the HyOS990 images and descriptors are checked.
verify-images Checks each image with the project key, without checking the modified Samsung vbmeta.
key      Prepares the key (PKCS#8 and AVB public key) in out/tools/avb/keys/.
key-id   SHA-256 of the AVB public key (incremental stamps).
EOF
}

# Key in PKCS#8 (avbroot does not read PKCS#1) and public key in AVB format, rebuilt
# when the source key changes.
prepare_key() {
    [[ -f $KEY_SRC ]] || fail "AVB key missing: $KEY_SRC"
    local id; id=$(sha256sum < "$KEY_SRC" | cut -c1-16)
    KEY_PEM="$KEY_DIR/$id.pem" KEY_PUB="$KEY_DIR/$id.avbpubkey"
    if [[ ! -f $KEY_PEM || ! -f $KEY_PUB ]]; then
        mkdir -p -- "$KEY_DIR"; chmod 700 "$KEY_DIR"
        openssl pkcs8 -topk8 -nocrypt -in "$KEY_SRC" -out "$KEY_PEM.tmp" 2>/dev/null || fail "Invalid AVB key: $KEY_SRC"
        chmod 600 "$KEY_PEM.tmp"; mv -f -- "$KEY_PEM.tmp" "$KEY_PEM"
        avbroot key extract-avb -k "$KEY_PEM" -o "$KEY_PUB" --log-level warn ||
            fail 'Key incompatible with AVB (the format requires RSA with exponent 65537).'
    fi
}
pubkey_hex() { od -An -v -tx1 "$KEY_PUB" | tr -d ' \n'; }
has_footer() { [[ $(tail -c 64 -- "$1" | head -c 4 | tr -d '\0') == AVBf ]]; }
# Partition described by the single data descriptor (Hash or HashTree) of an image.
data_partition() { # data_partition IMAGE TMP
    avbroot avb unpack -q -i "$1" --output-info "$2/dp.toml" --no-output-raw --log-level warn || return 1
    toml2json "$2/dp.toml" | jq -r '[.header.descriptors[] | select(.type == "Hash" or .type == "HashTree") | .partition_name] | join(" ")'
}
toml2json() { yq -p toml -o json '.' "$1"; }

cmd_sign() {
    local img=$1 part=$2 model=$3 fixed=${4:-} tmp names
    [[ -f $img && -f $model ]] || fail "sign: image or template missing ($img, $model)."
    prepare_key
    tmp=$(mktemp -d "$(dirname -- "$img")/.avb.XXXXXX")
    AVB_TMPS+=("$tmp")
    if has_footer "$img"; then
        names=$(data_partition "$img" "$tmp") || fail "Unreadable AVB footer in $img."
        [[ $names == "$part" ]] || fail "$img describes \"$names\", expected \"$part\"."
        avbroot avb repack -q -i "$img" -o "$tmp/out.img" -k "$KEY_PEM" --force --log-level warn ||
            fail "Failed to re-sign $img."
    else
        if [[ $model == *.toml ]]; then cp -- "$model" "$tmp/model.toml"
        else
            avbroot avb unpack -q -i "$model" --output-info "$tmp/model.toml" --no-output-raw --log-level warn ||
                fail "Template without AVB footer: $model"
        fi
        # The template must have exactly one data descriptor, of the same partition.
        names=$(toml2json "$tmp/model.toml" | jq -r '[.header.descriptors[] | select(.type == "Hash" or .type == "HashTree") | .partition_name] | join(" ")')
        [[ $names == "$part" ]] || fail "Template $model describes \"$names\", expected \"$part\"."
        toml2json "$tmp/model.toml" | jq --arg a "$ALGORITHM" '.header.algorithm_type = $a' |
            yq -p json -o toml '.' > "$tmp/info.toml"
        local -a size=(--recompute-size); [[ $fixed == --fixed-size ]] && size=()
        avbroot avb pack -q -o "$tmp/out.img" --input-info "$tmp/info.toml" --input-raw "$img" \
            "${size[@]}" -k "$KEY_PEM" --force --log-level warn || fail "Failed to generate the AVB footer of $img."
    fi
    mv -f -- "$tmp/out.img" "$img"
}

cmd_vbmeta() {
    local stock='' images='' parts='' output='' boot='' dtbo='' flags=0 tmp p
    while [[ $# -gt 0 ]]; do
        [[ $# -ge 2 ]] || fail "vbmeta: missing value for $1."
        case $1 in
            --stock) stock=$2 ;; --images) images=$2 ;; --parts) parts=$2 ;; --output) output=$2 ;;
            --boot) boot=$2 ;; --dtbo) dtbo=$2 ;; --flags) flags=$2 ;;
            *) fail "vbmeta: unknown option: $1" ;;
        esac
        shift 2
    done
    [[ -f $stock && -d $images && -n $parts && -n $output ]] || fail 'vbmeta: provide --stock, --images, --parts and --output.'
    [[ $flags =~ ^[0-3]$ ]] || fail 'vbmeta: --flags must be 0 to 3.'
    prepare_key
    tmp=$(mktemp -d "${TMPDIR:-/tmp}/hyos-vbmeta.XXXXXX")
    AVB_TMPS+=("$tmp")
    avbroot avb unpack -q -i "$stock" --output-info "$tmp/stock.toml" --log-level warn || fail "Unreadable factory vbmeta: $stock"
    toml2json "$tmp/stock.toml" > "$tmp/stock.json"
    # Descriptors of the super partitions: tree and properties from each image footer.
    echo '[]' > "$tmp/parts.json"
    for p in $parts; do
        [[ -f $images/$p.img ]] || fail "vbmeta: image missing: $images/$p.img"
        avbroot avb unpack -q -i "$images/$p.img" --output-info "$tmp/$p.toml" --no-output-raw --log-level warn ||
            fail "vbmeta: $p.img without AVB footer (run the images stage)."
        toml2json "$tmp/$p.toml" | jq --arg p "$p" '[.header.descriptors[] |
            select((.type == "HashTree" and .partition_name == $p) or .type == "Property")]' > "$tmp/p.json"
        [[ $(jq '[.[] | select(.type == "HashTree")] | length' "$tmp/p.json") == 1 ]] || fail "vbmeta: $p.img without hash tree."
        jq -s 'add' "$tmp/parts.json" "$tmp/p.json" > "$tmp/n.json" && mv -- "$tmp/n.json" "$tmp/parts.json"
    done
    local chain_boot=false chain_dtbo=false
    [[ -n $boot ]] && chain_boot=true
    [[ -n $dtbo ]] && chain_dtbo=true
    jq --slurpfile parts "$tmp/parts.json" --arg key "$(pubkey_hex)" --arg alg "$ALGORITHM" \
       --argjson flags "$flags" --argjson cb "$chain_boot" --argjson cd "$chain_dtbo" \
       --argjson loc "$BOOT_ROLLBACK_LOCATION" --arg res "$CHAIN_RESERVED" '
        ($parts[0]) as $new
        | ([$new[] | select(.type == "HashTree") | .partition_name]) as $tree
        | ([$new[] | select(.type == "Property") | .key]) as $props
        | .header.algorithm_type = $alg
        | .header.flags = $flags
        | .header.descriptors = (
            [ .header.descriptors[]
              # factory trees of the super partitions: replaced by the new ones
              | select(.type != "HashTree")
              # repeated properties: the HyOS990 image ones win
              | select(.type != "Property" or ((.key) as $k | $props | index($k) | not))
              # HyOS990 boot: the factory hash goes, the chain comes in
              | select(($cb and .type == "Hash" and .partition_name == "boot") | not)
              | if $cd and .type == "ChainPartition" and .partition_name == "dtbo" then .public_key = $key else . end
            ]
            + (if $cb then [{type: "ChainPartition", rollback_index_location: $loc, partition_name: "boot",
                             public_key: $key, flags: 0, reserved: $res}] else [] end)
            + $new )' "$tmp/stock.json" | yq -p json -o toml '.' > "$tmp/vbmeta.toml"
    avbroot avb pack -q -o "$tmp/vbmeta.img" --input-info "$tmp/vbmeta.toml" --recompute-size \
        -k "$KEY_PEM" --force --log-level warn || fail 'Failed to build the vbmeta.'
    mv -f -- "$tmp/vbmeta.img" "$output"
    info "- vbmeta: signed ($ALGORITHM, flags=$flags); trees: $parts; boot $($chain_boot && echo 'chained to the project key' || echo 'factory'); dtbo $($chain_dtbo && echo 'chained to the project key' || echo 'factory')"
}

# Factory partitions whose data does not verify on the computer even in the original firmware
# (the Samsung CSC prism.img fails its own tree; the final content is defined on the
# device). HyOS990 does not change them; their signature is still checked.
STOCK_DATA_EXCEPTIONS='prism optics'

cmd_verify() {
    local vbmeta=$1 dir=$2 stockpkg=${3:-} tmp f log name p n=0 bad
    [[ -f $vbmeta && -d $dir ]] || fail 'verify: provide the vbmeta and the images directory.'
    prepare_key
    # In out/: converted sparse images take space (prism is about 1 GB).
    mkdir -p -- "$HYOS_OUT_DIR/tmp"
    tmp=$(mktemp -d "$HYOS_OUT_DIR/tmp/avb-verify.XXXXXX")
    AVB_TMPS+=("$tmp")
    avbroot avb unpack -q -i "$vbmeta" --output-info "$tmp/root.toml" --log-level warn || fail "Unreadable vbmeta: $vbmeta"
    toml2json "$tmp/root.toml" > "$tmp/root.json"
    # 1) Each HyOS990 image referenced by the vbmeta: footer signed with the key, and data.
    # 2) Consistency: the descriptor in the vbmeta is identical to the image footer one.
    while IFS=$'\t' read -r p kind; do
        [[ -f $dir/$p.img ]] || continue
        log=$(avbroot avb verify -i "$dir/$p.img" -p "$KEY_PUB" 2>&1) &&
            grep -q 'Successfully verified' <<< "$log" || { printf '%s\n' "$log" >&2; fail "Image $p.img does not verify with the project key."; }
        if [[ $kind != ChainPartition ]]; then
            avbroot avb unpack -q -i "$dir/$p.img" --output-info "$tmp/$p.toml" --no-output-raw --log-level warn
            toml2json "$tmp/$p.toml" | jq --arg p "$p" '.header.descriptors[] | select(.partition_name == $p)' > "$tmp/img.json"
            jq --arg p "$p" '.header.descriptors[] | select(.partition_name == $p)' "$tmp/root.json" > "$tmp/root-d.json"
            cmp -s <(jq -S . "$tmp/img.json") <(jq -S . "$tmp/root-d.json") || fail "Descriptor of $p in the vbmeta differs from the $p.img footer."
        fi
        n=$((n + 1))
    done < <(jq -r '.header.descriptors[] | select(.partition_name) | "\(.partition_name)\t\(.type)"' "$tmp/root.json")
    (( n > 0 )) || fail 'verify: no HyOS990 image found for the vbmeta.'
    # 3) Full recursive check, with the referenced factory partitions
    # (only with the factory package; the extractor does not keep it).
    if [[ -z $stockpkg ]]; then
        info "- AVB verified: $n HyOS990 image(s) with the project key (data and consistency with the vbmeta); chained factory partitions not checked (factory package not kept)."
        return 0
    fi
    mkdir -p -- "$tmp/all"
    if [[ -n $stockpkg ]]; then
        for f in AP/boot.img AP/dtbo.img AP/recovery.img CSC/prism.img CSC/optics.img BL/ldfw.img BL/tzsw.img BL/harx.bin BL/keystorage.bin BL/sboot.bin; do
            [[ -f $stockpkg/$f ]] || continue
            name=${f##*/}; name=${name%.*}; [[ $name != sboot ]] || name=bootloader
            if [[ $(od -An -tx1 -N4 "$stockpkg/$f" | tr -d ' ') == 3aff26ed ]]; then
                simg2img "$stockpkg/$f" "$tmp/all/$name.img" || fail "Failed to convert $f (sparse)."
            else
                ln -sf -- "$(readlink -f -- "$stockpkg/$f")" "$tmp/all/$name.img"
            fi
        done
    fi
    for f in "$dir"/*.img; do [[ -e $f ]] && ln -sf -- "$(readlink -f -- "$f")" "$tmp/all/${f##*/}"; done
    ln -sf -- "$(readlink -f -- "$vbmeta")" "$tmp/all/vbmeta.img"
    if ! log=$(avbroot avb verify -i "$tmp/all/vbmeta.img" -p "$KEY_PUB" 2>&1); then
        bad=$(grep -oE 'Failed to verify hash tree descriptor for: [a-z_]+' <<< "$log" | awk '{print $NF}' | sort -u | tr '\n' ' ')
        # Accepted only if the failure is in the data of a listed factory partition and no
        # signature failed (the signature phase comes before the data phase).
        if [[ -n $bad ]] && ! grep -qiE 'untrusted|signature' <<< "$log" &&
            [[ -z $(for p in $bad; do [[ " $STOCK_DATA_EXCEPTIONS " == *" $p "* ]] || echo "$p"; done) ]]; then
            info "  Warning: factory data of $bad does not verify (known Samsung package issue; partition not changed by HyOS990)."
        else
            printf '%s\n' "$log" >&2; fail 'Recursive AVB check failed.'
        fi
    fi
    info "- AVB verified: $n HyOS990 image(s) with the project key (data and consistency with the vbmeta); full chain verified."
}

action=${1:-}
[[ -n $action ]] || { help; exit 1; }
shift
case $action in
    verify-images)
        [[ $# == 1 && -d $1 ]] || fail 'verify-images: provide the images directory.'
        prepare_key
        n=0
        for img in "$1"/*.img; do
            [[ -f $img ]] || continue
            log=$(avbroot avb verify -i "$img" -p "$KEY_PUB" 2>&1) &&
                grep -q 'Successfully verified' <<< "$log" || { printf '%s\n' "$log" >&2; fail "Invalid AVB footer: $img"; }
            n=$((n + 1))
        done
        (( n > 0 )) || fail 'No image to check.'
        info "- AVB: $n images checked individually; the Samsung vbmeta with changed flags has no recomputed signature nor a chain consistent with the port." ;;
    -h|--help) help ;;
    key) prepare_key; printf '%s\n' "$KEY_PEM" ;;
    pubkey) prepare_key; printf '%s\n' "$KEY_PUB" ;;
    key-id) prepare_key; sha256sum < "$KEY_PUB" | cut -c1-64 ;;
    sign) [[ $# -ge 3 ]] || fail 'sign: IMAGE PARTITION TEMPLATE [--fixed-size]'; cmd_sign "$@" ;;
    vbmeta) cmd_vbmeta "$@" ;;
    verify) [[ $# -ge 2 && $# -le 3 ]] || fail 'verify: VBMETA DIR [FACTORY_PACKAGE]'; cmd_verify "$@" ;;
    *) fail "Unknown action: $action (see --help)" ;;
esac
