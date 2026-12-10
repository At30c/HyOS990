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
hwproc_rel=odm/lib64/camera/plugins/capture/com.xiaomi.plugin.hwproc.so
[[ -f $adapter/vendor/lib64/libmicamera_adapter.so && -f $adapter/$hwproc_rel ]] || {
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
# Our CPU hwproc (multi-frame noise reduction), in place of rodin's MediaTek one: installed before
# the graphs are rewritten, so scripts/micam_graphs.pl keeps its MFNR nodes (08/12/2026).
mkdir -p "$output/${hwproc_rel%/*}"
install -m 0644 -- "$adapter/$hwproc_rel" "$output/$hwproc_rel"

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
# step 5). The RAW modes come one at a time (docs/micam-raw2yuv.md): the super night (rear)
# first, 09/12/2026; its graph, RawSuperlightSnapshot, takes the RAW16 burst of the modes in
# $raw_signatures, our hwproc merges it in place of rodin's ArcSoft node (whose GPU kernels do not
# compute on the Mali-G77, so that plugin stays out: docs/micam-raw-plugins.md) and develops the
# result. The MediaTek, APU and other RAW plugins stay out; the graphs bypass their nodes (section 3).
plugins=(common/com.xiaomi.plugin.memcpy common/com.xiaomi.plugin.movieeffect
    common/com.xiaomi.plugin.movieeffectneon capture/com.xiaomi.plugin.swflip
    capture/com.xiaomi.plugin.swjpegencode capture/com.xiaomi.plugin.filter capture/com.xiaomi.plugin.watermarkV2
    zsl/com.xiaomi.zsl.default zsl/com.xiaomi.zsl.dsac
    zsl/com.xiaomi.zsl.hdr)
# The stream configuration modes (Signature, or Signature:role) that keep their RAW16 stream
# (section 4; Single:0 for the auto super night of the photo mode, 09/12/2026), and the
# engine pipelines that take it (section 3, scripts/micam_graphs.pl --raw).
raw_signatures=(RearSuperNight Single:0)
# Stream configuration modes (Signature:role) given the super night feature bit (section 4).
night_se_modes=(Single:0)
raw_pipelines=(RawSuperlightSnapshot)
# Our empty libmtkcam_metadata.so and libgralloc_extra.so (DT_NEEDED of the RAW plugins, nothing
# imported): in place of rodin's MediaTek ones, so their closure (libmtkcam_*, libged...) stays out.
mtk_stubs=(libmtkcam_metadata.so libgralloc_extra.so)
for stub in "${mtk_stubs[@]}"; do
    [[ -f $adapter/odm/lib64/$stub ]] || { echo "Error: $stub missing from the adapter result." >&2; exit 1; }
    install -m 0644 -- "$adapter/odm/lib64/$stub" "$output/odm/lib64/"
done
for plugin in "${plugins[@]}"; do
    target=$plugin; [[ $plugin == zsl/* ]] || target=plugins/$plugin
    mkdir -p "$output/odm/lib64/camera/${target%/*}"
    install -m 0644 -- "$rodin/odm/lib64/camera/$target.so" "$output/odm/lib64/camera/$target.so"
    while IFS= read -r needed; do queue+=("$needed"); done < <(
        "$readelf" -d "$rodin/odm/lib64/camera/$target.so" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
done
while IFS= read -r needed; do queue+=("$needed"); done < <(
    "$readelf" -d "$output/$hwproc_rel" | sed -n 's/.*Shared library: \[\([^]]*\)\].*/\1/p')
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
        libmicamera_adapter.so|libmialgoengine_custom.so|libmtkcam_metadata.so|libgralloc_extra.so) continue ;;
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
mapfile -t graph_notes < <(perl "$root/scripts/micam_graphs.pl" --raw "$(IFS=,; echo "${raw_pipelines[*]}")" \
    "$output/odm/lib64/camera" "$output"/odm/etc/camera/xiaomi/*.json)
# The auto super night of the photo mode (09/12/2026): the engine picks the graph file by operation
# mode, so the single photo mode (0x8005) keeps frontsinglesnapshot.json for its super night burst
# too; rodin's photo graph (SatSnapshot) carries every branch and the engine prunes the links of
# source ports that got no image. The RAW graph's chain from its source up to the first node the
# photo graph already has (SourceBuffer:0 RAW16 -> RawSuperlight -> Raw2Yuv) is copied in, its last
# link sent to the join node: a normal photo (YUV on port 3) prunes it, the burst (RAW16 on port 0)
# prunes the rest. The join is the JPEG encoder: the pruner bypasses the plugins that are off for
# the shot (filter, swflip, movie effect, watermark) along their first input link only, so a RAW
# link into the filter was left dangling and the engine aborted (getOutputLinks, 09/12/2026). The
# night photo has no filter or watermark yet. (target:RAW graph:join instance)
night_grafts=(frontsinglesnapshot.json:rearsupernightsnapshot.json:swjpegInstance1)
graft_filter='
    def chain($links; $known; $from):
        $links[] | select(.SrcPort.NodeInstance == $from) as $l
        | if ($known | index([$l.DstPort.NodeInstance])) != null then [$l]
          else [$l] + [chain($links; $known; $l.DstPort.NodeInstance)] | flatten end;
    (.NodesList.Node | map(.NodeInstance)) as $known
    | ([chain($src.PortLinkages.Link; $known + ["SinkBuffer"]; "SourceBuffer")] | flatten | unique) as $add
    | ($add | map(.DstPort.NodeInstance)) as $dst
    | if any($add[]; .DstPort.NodeInstance == "SinkBuffer") then error("graft reaches the sink") else . end
    | if ($known | index([$join])) == null then error("no join node \($join)") else . end
    | ($add | map(.DstPort.NodeInstance as $d | if ($known | index([$d])) != null
                  then .DstPort = {NodeInstance: $join, PortId: 0} else . end)) as $add
    | .NodesList.Node += [$src.NodesList.Node[] | select(.NodeInstance as $n | ($dst | index([$n])) != null
                                                          and ($known | index([$n])) == null)]
    | .PortLinkages.Link += $add'
for graft in "${night_grafts[@]}"; do
    IFS=: read -r target_name source_name join <<< "$graft"
    target=$output/odm/etc/camera/xiaomi/$target_name source=$output/odm/etc/camera/xiaomi/$source_name
    "$jq" --slurpfile src "$source" --arg join "$join" '$src[0] as $src | '"$graft_filter" "$target" \
        > "$target.new"
    mv -- "$target.new" "$target"
    graph_notes+=("  $target_name: $("$jq" '.NodesList.Node | length' "$target") nodes, $("$jq" \
        '.PortLinkages.Link | length' "$target") links after grafting the RAW chain of $source_name into $join")
done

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
# RAW16 (32) stays in the modes whose graph keeps a RAW plugin ($raw_signatures, section 2): the
# Samsung HAL produces it and our hwproc develops it (Raw2Yuv nodes, docs/micam-raw2yuv.md). It
# gets camera write + CPU read/write often like the other internal streams (rodin's night stream
# had CPU read/write only, usage 3).
# FeatureMask bit 8 (256) turns on the super night in a mode: the policy then reads
# MIVISuperNightSupportMask (initSupernightCapabilities) and the frame results of the scene
# detector (DeviceSessionPolicyImpl::updateSuperNightStatus: NonSemanticScene {3, 256} = SE,
# {3, 512} = ELLC). rodin's photo mode is RearSat (501, with the bit); ours is the single rear
# camera mode (Single, 17, without it), so the bit is added there ($night_se: Signature and role,
# docs/micam-raw-plugins.md).
# A mode keeps RAW16 when $raws names its Signature, or Signature:role for one of its roles.
raw_def='def israw: (.Signature // "") as $s | ($raws | index([$s]) != null)
    or any(.RoleIds // [] | .[]; . as $r | $raws | index(["\($s):\($r)"]) != null);'
stream_filter="$raw_def"'
    def keep($raw): .format as $f | any([17, 33, 34, 35, 4096, 9476][]; . == $f) or ($f == 32 and $raw);
    .ModeList.Mode |= map(israw as $raw
        | (((.Signature // "") as $s | .RoleIds // [] | any(. as $r | $night_se | index(["\($s):\($r)"]) != null))) as $se
        | if $se and ((.FeatureMask // 0) % 512 < 256) then .FeatureMask = (.FeatureMask // 0) + 256 else . end
        | .StreamConfig |= ((. // [])
        | map(select(keep($raw))
            | if .format == 32 then .usage = 131123 else . end
            | if (.format == 4096 or .format == 9476) and (has("stream_prop") | not) then .stream_prop = 17 else . end
            | if .format == 17 or .format == 4096 or .format == 9476 then .format = 35 else . end
            | if .usage == 0 then .usage = 131123 else . end)))'
dropped_filter="$raw_def"'[.ModeList.Mode[] | israw as $raw
    | .StreamConfig[]? | select(.format as $f | any([17, 33, 34, 35, 4096, 9476][]; . == $f) or ($f == 32 and $raw) | not)
    | .format] | group_by(.) | map("\(.[0])x\(length)") | join(" ")'
raws=$(printf '%s\n' "${raw_signatures[@]}" | "$jq" -Rsc 'split("\n") | map(select(length > 0))')
night_se=$(printf '%s\n' "${night_se_modes[@]}" | "$jq" -Rsc 'split("\n") | map(select(length > 0))')
raw_roles='[]'
stream_notes=()
for file in "$rodin"/odm/etc/camera/xiaomi/mivivendorstreamconfig*.json; do
    name=${file##*/}
    clean=$(strip_comments "$file")
    "$jq" -e '.ModeList.Mode | length > 0' <<< "$clean" > /dev/null || {
        echo "Error: $name: no ModeList.Mode after removing the comments." >&2; exit 1;
    }
    dropped=$("$jq" -r --argjson raws "$raws" "$dropped_filter" <<< "$clean")
    "$jq" --argjson raws "$raws" --argjson night_se "$night_se" "$stream_filter" <<< "$clean" \
        > "$output/odm/etc/camera/xiaomi/$name"
    # The camera roles of the RAW modes (the photographer formats below keep RAW16 for them).
    raw_roles=$("$jq" -c --argjson raws "$raws" --argjson roles "$raw_roles" \
        "$raw_def"'$roles + [.ModeList.Mode[] | select(israw)
         | .RoleIds[]?] | unique' <<< "$clean")
    modes=$("$jq" '.ModeList.Mode | length' "$output/odm/etc/camera/xiaomi/$name")
    kept=$("$jq" '[.ModeList.Mode[].StreamConfig[]] | length' "$output/odm/etc/camera/xiaomi/$name")
    stream_notes+=("$name: $modes modes, $kept internal streams kept, dropped formats (format x count): ${dropped:-none}")
done
(( ${#stream_notes[@]} )) || { echo 'Error: no mivivendorstreamconfig*.json in rodin.' >&2; exit 1; }
# The photographer and preview input formats (mivistreamformat.json) name the same vendor streams:
# the core looks the preview source up by format (prevType 0 was 4096), so they get the same
# rewrite; the formats without a stream go. Internal streams with no usage get camera write + CPU
# read/write often (0x20033, as rodin's RAW streams): the algorithm engine maps them. The super
# night photographer (phgType 3, RAW16 in every role) keeps RAW16 for the roles of the RAW modes.
raw_photographers='[3]'
format_filter='def conv($keep32): map(if . == 8222 or . == 538982489 then empty
        elif . == 32 and $keep32 then 32
        elif ([4096, 17, 8705, 32, 54, 9476] | index(.)) != null then 35 else . end)
        | reduce .[] as $f ([]; if index([$f]) then . else . + [$f] end);
    .RoleIdList.CameraRole |= map(.RoleId as $r
        | if has("PhgStreamFormat") then .PhgStreamFormat |= map(. as $p | .format |= conv(
              ($roles | index([$r])) != null and ($phg | index([$p.phgType])) != null)) else . end
        | if has("PrevStreamFormat") then .PrevStreamFormat |= map(.format |= conv(false)) else . end)'
strip_comments "$rodin/odm/etc/camera/xiaomi/mivistreamformat.json" | \
    "$jq" --argjson roles "$raw_roles" --argjson phg "$raw_photographers" "$format_filter" \
    > "$output/odm/etc/camera/xiaomi/mivistreamformat.json"
stream_notes+=("mivistreamformat.json: photographer and preview input formats rewritten the same way; RAW16 kept for photographer types $raw_photographers in roles $raw_roles")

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
