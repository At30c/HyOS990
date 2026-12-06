#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: assembles the Xiaomi MIVI camera stack for the Exynos 990 as a partition tree
# (OUTPUT/vendor, OUTPUT/odm), shared by the device test kit (scripts/micam_test_kit.sh) and the
# port module (platforms/exynos990/port/vendor/Xiaomi MIVI camera):
# - our adapter, service and hyos_micam.conf (scripts/micam_adapter_build.sh result);
# - the rodin libraries the provider and policy need, resolved like the vendor linker: what the
#   port vendor or the LLNDK already has is not shipped (libmialgoengine_custom.so is ours),
#   plus rodin's libui in vendor/lib64/mivi for the service alone (GraphicBuffer layout);
# - the rodin /odm/etc/camera configuration (the xiaomi directory and the small top-level files);
# - the rodin engine plugins that need only the CPU and the ZSL selectors, with the engine graphs
#   rewritten to bypass the nodes of the plugins left out (scripts/micam_graphs.pl); rodin's memcpy
#   plugin is patched into the scaler node (service/scaler.cpp);
# - our mivivendorstreamconfig*.json, derived from rodin's: every StreamConfig entry the Samsung
#   HAL cannot produce is dropped (the MediaTek private formats, RAW, Y8, P010) and the NV21
#   ZSL queue becomes YCbCr_420_888. Op modes, roles and the other fields stay rodin's.
# ABI and plan: docs/micam-adapter.md. By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
root=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$root/scripts/dependencies.sh"

device=y2slte port='' adapter='' output='' manifest=''
while (( $# )); do
    case $1 in
        y2s|y2slte) device=$1; shift ;;
        --port-dir|--adapter|--output|--manifest)
            (( $# >= 2 )) || { echo "Error: missing value for $1." >&2; exit 2; }
            case $1 in
                --port-dir) port=$2 ;; --adapter) adapter=$2 ;; --output) output=$2 ;;
                --manifest) manifest=$2 ;;
            esac
            shift 2 ;;
        --help|-h)
            echo 'Usage: bash scripts/micam_stack.sh [DEVICE] --output DIR [--port-dir DIR] [--adapter DIR] [--manifest FILE]'
            echo '  --port-dir: the port (with fs/), default out/port/DEVICE-lineage, else out/port/DEVICE.'
            echo '  --adapter: an adapter result, default out/micam-adapter/DEVICE/current.'
            exit 0 ;;
        *) echo "Error: unknown option: $1" >&2; exit 2 ;;
    esac
done
[[ -n $output ]] || { echo 'Error: --output is required.' >&2; exit 2; }
hyos_check_dependencies camera build
if [[ -z $port ]]; then
    port="$HYOS_OUT_DIR/port/$device-lineage"
    [[ -d $port ]] || port="$HYOS_OUT_DIR/port/$device"
fi
port=$(readlink -m -- "$port")
adapter=$(readlink -m -- "${adapter:-$HYOS_OUT_DIR/micam-adapter/$device/current}")
output=$(readlink -m -- "$output")
# The rodin files (blobs/rodin recipe, copied into out/blobs/rodin by scripts/blobs.sh fetch rodin).
rodin=$(bash "$root/scripts/blobs.sh" path rodin 2>/dev/null) || {
    echo 'Error: rodin blobs missing or outdated: run bash scripts/blobs.sh fetch rodin.' >&2; exit 1;
}
rodin_version=$(sed -n 's/^HYPEROS=//p' "$rodin/device-blob.conf")
readelf="$HYOS_AUDIO_NDK_DIR/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf"
jq=$(command -v jq || true)
[[ -n $jq ]] || jq="$HYOS_TOOLS_DIR/hyperos/bin/jq"
system="$port/fs/system/system"
[[ -d $system ]] || system="$port/fs/system"
[[ -f $adapter/vendor/lib64/libmicamera_adapter.so ]] || {
    echo "Error: adapter result missing: $adapter (scripts/micam_adapter_build.sh)." >&2; exit 1;
}
[[ -f $system/etc/llndk.libraries.txt && -d $port/fs/vendor/lib64 ]] || { echo "Error: port not found: $port" >&2; exit 1; }
[[ -d $rodin/vendor/lib64 && -d $rodin/odm/etc/camera/xiaomi ]] || {
    echo "Error: rodin blobs incomplete: $rodin (blobs/rodin/proprietary-files.txt)." >&2; exit 1;
}
[[ -x $jq ]] || { echo 'Error: jq missing (scripts/dependencies.sh install hyperos).' >&2; exit 1; }
mapfile -t llndk < "$system/etc/llndk.libraries.txt"

# 1. Ours.
mkdir -p "$output/vendor/lib64" "$output/vendor/bin/hw" "$output/vendor/etc" "$output/odm/lib64"
install -m 0644 -- "$adapter/vendor/lib64/libmicamera_adapter.so" "$adapter/vendor/lib64/libmialgoengine_custom.so" \
    "$output/vendor/lib64/"
install -m 0755 -- "$adapter/vendor/bin/hw/hyos_micam_service" "$adapter/vendor/bin/hw/hyos_misys_service" \
    "$output/vendor/bin/hw/"
install -m 0644 -- "$adapter/vendor/etc/hyos_micam.conf" "$output/vendor/etc/"

# 2. rodin library closure of the provider and the policy.
# In the port: not shipped, unless it is the rodin file itself (installed by an earlier run of
# the port module, whose outputs are still in the port while its compile.sh runs again).
in_port() {
    local file="$port/fs/vendor/lib64/$1"
    [[ -e $file || -L $file ]] || return 1
    ! cmp -s -- "$file" "$rodin/vendor/lib64/$1"
}
declare -A seen=()
queue=(libmicamera_aidl_provider.so libmicamera_hal_policy.so)
# The algorithm engine plugins that need only the CPU (05/12/2026), and the ZSL selectors; the
# photo filter and the watermark (GLES, no MediaTek library in their closure: 06/12/2026, plan
# step 5). The MediaTek, ArcSoft, APU and RAW plugins stay out; the graphs bypass their nodes
# (section 3).
plugins=(common/com.xiaomi.plugin.memcpy common/com.xiaomi.plugin.movieeffect
    common/com.xiaomi.plugin.movieeffectneon capture/com.xiaomi.plugin.swflip
    capture/com.xiaomi.plugin.swjpegencode capture/com.xiaomi.plugin.filter capture/com.xiaomi.plugin.watermarkV2
    zsl/com.xiaomi.zsl.default zsl/com.xiaomi.zsl.dsac
    zsl/com.xiaomi.zsl.hdr)
for plugin in "${plugins[@]}"; do
    target=$plugin; [[ $plugin == zsl/* ]] || target=plugins/$plugin
    mkdir -p "$output/odm/lib64/camera/${target%/*}"
    install -m 0644 -- "$rodin/odm/lib64/camera/$target.so" "$output/odm/lib64/camera/$target.so"
    while IFS= read -r needed; do queue+=("$needed"); done < <(
        "$readelf" -d "$rodin/odm/lib64/camera/$target.so" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
done
# rodin's memcpy plugin becomes the scaler node: the engine puts its memcpy instance between the
# private preview (4032x3024) and the app preview sink (1440x1080), and the plugin refused buffers
# of different size or format (MemcpyPlugin::processRequest compares width, height and format of
# input and output, 05/12/2026). The three b.ne of those checks become nops and its
# PluginUtils::miCopyBuffer import becomes hyos_micam_resize (service/scaler.cpp, exported by
# hyos_micam_service, same (output, input) arguments). Each byte is checked first.
memcpy_so="$output/odm/lib64/camera/plugins/common/com.xiaomi.plugin.memcpy.so"
perl -e '
    my ($file) = @ARGV;
    open my $fh, "+<:raw", $file or die "$file: $!\n";
    local $/; my $elf = <$fh>;
    my $old = "_ZN7mialgo211PluginUtils12miCopyBufferEPNS_13MiImageBufferES2_";
    my $new = "hyos_micam_resize";
    my $at = index($elf, "\0$old\0");
    die "memcpy plugin: miCopyBuffer import not found (another rodin build?)\n" if $at < 0;
    substr($elf, $at + 1, length $old) = $new . ("\0" x (length($old) - length $new));
    my $nop = pack "V", 0xd503201f;
    for ([0x44b0, 0x54000b61], [0x44c0, 0x54000ae1], [0x44d0, 0x54000a61]) {
        my ($off, $insn) = @$_;
        die sprintf("memcpy plugin: unexpected instruction at %#x (another rodin build?)\n", $off)
            unless unpack("V", substr($elf, $off, 4)) == $insn;
        substr($elf, $off, 4) = $nop;
    }
    seek $fh, 0, 0; print $fh $elf; close $fh or die "$file: $!\n";
' "$memcpy_so"
shipped=() skipped=()
while (( ${#queue[@]} )); do
    name=${queue[0]}; queue=("${queue[@]:1}")
    [[ -z ${seen[$name]:-} ]] || continue
    seen[$name]=1
    case $name in
        libmicamera_adapter.so|libmialgoengine_custom.so) continue ;;
    esac
    in_port "$name" && continue
    printf '%s\n' "${llndk[@]}" | grep -qxF -- "$name" && continue
    source_file=''
    for partition in vendor odm; do
        [[ -f $rodin/$partition/lib64/$name ]] || continue
        source_file=$rodin/$partition/lib64/$name
        install -m 0644 -- "$source_file" "$output/$partition/lib64/"
        shipped+=("$partition/lib64/$name")
        break
    done
    [[ -n $source_file ]] || { echo "Error: $name not found in the port, LLNDK or rodin (add it to blobs/rodin/proprietary-files.txt and run bash scripts/blobs.sh update rodin)." >&2; exit 1; }
    while IFS= read -r needed; do queue+=("$needed"); done < <(
        "$readelf" -d "$source_file" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
done

# rodin's libui for the MIVI process only (hyos_micam_service RUNPATH): the core was built with
# its GraphicBuffer layout. Its dependencies the port lacks go to vendor/lib64 as usual.
mkdir -p "$output/vendor/lib64/mivi"
install -m 0644 -- "$rodin/vendor/lib64/libui.so" "$output/vendor/lib64/mivi/"
shipped+=("vendor/lib64/mivi/libui.so")
while IFS= read -r needed; do
    { [[ -e $output/vendor/lib64/$needed ]] || in_port "$needed"; } && continue
    printf '%s\n' "${llndk[@]}" | grep -qxF -- "$needed" && continue
    [[ -f $rodin/vendor/lib64/$needed ]] || { echo "Error: $needed (rodin libui) not found." >&2; exit 1; }
    install -m 0644 -- "$rodin/vendor/lib64/$needed" "$output/vendor/lib64/"
    shipped+=("vendor/lib64/$needed")
done < <("$readelf" -d "$rodin/vendor/lib64/libui.so" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')

# 3. Camera configuration: the xiaomi directory and the small top-level files (not the models).
mkdir -p "$output/odm/etc/camera"
cp -r --no-preserve=mode,ownership -- "$rodin/odm/etc/camera/xiaomi" "$output/odm/etc/camera/"
find "$rodin/odm/etc/camera" -maxdepth 1 -type f -size -1M -exec install -m 0644 -- {} "$output/odm/etc/camera/" \;
# The engine graphs: the nodes of the plugins left out are bypassed (scripts/micam_graphs.pl); a
# graph with a node that cannot load fails as a whole, and the engine then crashed (05/12/2026).
mapfile -t graph_notes < <(perl "$root/scripts/micam_graphs.pl" "$output/odm/lib64/camera" \
    "$output"/odm/etc/camera/xiaomi/*.json)

# 4. Stream configuration for the Samsung HAL. rodin's files carry // and /* */ comments.
strip_comments() {
    perl -0777 -pe 's{("(?:\\.|[^"\\])*")|//[^\n]*|/\*.*?\*/}{defined $1 ? $1 : ""}gse' -- "$1"
}
# Formats the Samsung HAL produces for the core's internal streams: NV21 (17, rewritten to
# YCbCr_420_888 35), YCbCr_420_888 (35), IMPLEMENTATION_DEFINED (34) and BLOB (33). The MediaTek
# private 0x1000 stream (stream_prop 17, in every photo and video mode) is the realtime stream the
# core builds the app preview from: it becomes YCbCr_420_888 too (04/12/2026: without it the core
# kept every buffer of the single ZSL stream, stopped sending requests and the preview stayed
# dark). The video modes carry that stream (and the 4K UFBC 0x2504) without stream_prop, the
# MediaTek HAL knowing it by format: once rewritten it would be an ordinary snapshot stream and
# the realtime video session got no input (MiaOfflineSession::initialize: invalid params,
# 06/12/2026), so it gets stream_prop 17 (the private preview bit, isPrivPreview). 0x201e and Y8
# (detection streams) are dropped.
stream_filter='
    def keep: .format as $f | any([17, 33, 34, 35, 4096, 9476][]; . == $f);
    .ModeList.Mode |= map(.StreamConfig |= ((. // [])
        | map(select(keep)
            | if (.format == 4096 or .format == 9476) and (has("stream_prop") | not) then .stream_prop = 17 else . end
            | if .format == 17 or .format == 4096 or .format == 9476 then .format = 35 else . end
            | if .usage == 0 then .usage = 131123 else . end)))'
dropped_filter='[.ModeList.Mode[].StreamConfig[]? | select(.format as $f | any([17, 33, 34, 35, 4096, 9476][]; . == $f) | not)
    | .format] | group_by(.) | map("\(.[0])x\(length)") | join(" ")'
stream_notes=()
for file in "$rodin"/odm/etc/camera/xiaomi/mivivendorstreamconfig*.json; do
    name=${file##*/}
    clean=$(strip_comments "$file")
    "$jq" -e '.ModeList.Mode | length > 0' <<< "$clean" > /dev/null || {
        echo "Error: $name: no ModeList.Mode after removing the comments." >&2; exit 1;
    }
    dropped=$("$jq" -r "$dropped_filter" <<< "$clean")
    "$jq" "$stream_filter" <<< "$clean" > "$output/odm/etc/camera/xiaomi/$name"
    modes=$("$jq" '.ModeList.Mode | length' "$output/odm/etc/camera/xiaomi/$name")
    kept=$("$jq" '[.ModeList.Mode[].StreamConfig[]] | length' "$output/odm/etc/camera/xiaomi/$name")
    stream_notes+=("$name: $modes modes, $kept internal streams kept, dropped formats (format x count): ${dropped:-none}")
done
(( ${#stream_notes[@]} )) || { echo 'Error: no mivivendorstreamconfig*.json in rodin.' >&2; exit 1; }
# The photographer and preview input formats (mivistreamformat.json) name the same vendor streams:
# the core looks the preview source up by format (prevType 0 was 4096), so they get the same
# rewrite; the formats without a stream go. Internal streams with no usage get camera write + CPU
# read/write often (0x20033, as rodin's RAW streams): the algorithm engine maps them.
format_filter='def conv: map(if . == 8222 or . == 538982489 then empty
        elif ([4096, 17, 8705, 32, 54, 9476] | index(.)) != null then 35 else . end)
        | reduce .[] as $f ([]; if index([$f]) then . else . + [$f] end);
    walk(if type == "object" and has("format") and (.format | type) == "array"
        then .format |= conv else . end)'
strip_comments "$rodin/odm/etc/camera/xiaomi/mivistreamformat.json" | "$jq" "$format_filter" \
    > "$output/odm/etc/camera/xiaomi/mivistreamformat.json"
stream_notes+=("mivistreamformat.json: photographer and preview input formats rewritten the same way")

{
    printf 'HyOS990 Xiaomi MIVI camera stack (%s), rodin %s. The rodin files are Xiaomi binaries and\n' "$device" "$rodin_version"
    printf 'configuration from the rodin HyperOS; the adapter and service are GPL-3.0-or-later (At30c).\n'
    printf 'Adapter: %s\n' "$(readlink -f -- "$adapter")"
    printf 'Shipped rodin libraries (%d):\n' "${#shipped[@]}"
    printf '  %s\n' "${shipped[@]}"
    (( ${#skipped[@]} == 0 )) || { printf 'Skipped:\n'; printf '  %s\n' "${skipped[@]}"; }
    printf 'Stream configuration (StreamConfig rewritten for the Samsung HAL):\n'
    printf '  %s\n' "${stream_notes[@]}"
    printf 'Engine plugins (%d), graphs with bypassed nodes (%d):\n' "${#plugins[@]}" "${#graph_notes[@]}"
    printf '  %s\n' "${graph_notes[@]}"
} > "${manifest:-/dev/stdout}"
printf 'MIVI stack: %s (%s, %d rodin libraries)\n' "$output" "$(du -sh "$output" | cut -f1)" "${#shipped[@]}" >&2
