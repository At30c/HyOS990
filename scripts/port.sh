#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: port stage. Assembles the port partitions from the extractions (HyperOS and the
# LineageOS 24.0 vendor, per scripts/port.conf) and applies the modules in port/<partition>/<module>/
# in the order defined by priority and dependencies (AFTER/BEFORE).
# Module and partition names may contain spaces: no list is space-separated;
# everything travels in arrays or whole lines.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
trap 'echo "Port assembly interrupted. Rerun with --force to start over from the base." >&2; exit 130' INT
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
info() { printf '%s\n' "$*" >&2; }
# module_output LOG LABEL STATUS (02/01/2027): apply.sh and compile.sh write to their own LOG, never to
# the terminal (the smali dumps and apktool lines of the jar patches buried the rest of the build). The
# log is copied into the run logs (this script's and the outermost one, scripts/logging.sh); a failed
# script (STATUS != 0) also shows the end of its log and returns 1.
run_logs() { # the run logs (this script's and the outermost one), once each
    local f
    local -A seen=()
    for f in "${HYOS_RUN_LOG:-}" "${HYOS_TOP_LOG:-}"; do
        [[ -n $f && -f $f && -z ${seen[$f]+x} ]] || continue
        seen[$f]=1
        printf '%s\n' "$f"
    done
}
module_output() {
    local log=$1 label=$2 status=$3 f
    while IFS= read -r f; do
        { printf '### %s: output (%s)\n' "$label" "$log"; cat -- "$log"; printf '### %s: end (exit %s)\n' "$label" "$status"; } >> "$f"
    done < <(run_logs)
    (( status != 0 )) || return 0
    info "  $label failed (exit $status). Last lines of $log:"
    tail -n 40 -- "$log" | sed 's/^/    /' >&2
    return 1
}
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/device.sh"
source "$ROOT/scripts/progress.sh"

help() {
    cat <<'EOF'
Usage: scripts/port.sh [base|patches|apps|build|plan] [options]

Stages (incremental; the work_dir out/port/<device>/ is reused):
  base     copies the base of each partition (scripts/port.conf); only the partitions
           whose extraction changed are recopied.
  patches  applies the modules; each one has a fast SHA-256 of its directory, and only
           the changed ones (and earlier ones that touch the same paths) are undone
           from the base and reapplied; the rest stay as they are.
  apps     runs the compile.sh of the modules (APK/JAR) that changed and installs what
           they leave in HYOS_OUTPUT_DIR.
  build    base + patches + apps (default).
  plan     only lists the application order, without changing anything.

Options:
  --modules DIRECTORY  Modules root (default: port/)
  --base FILE          Source of each partition (default: PORT_CONFIG of the platform, or scripts/port.conf)
  --extract DIRECTORY  Extractions base (default: out/extract/)
  --output DIRECTORY   Destination (default: out/port/<device>/)
  --device DEVICE      a device of devices/ (default y2s); filters modules with DEVICES=
                       and PLATFORMS=, and adds the platform and device module layers
  --only REF           Assemble only this module (and what it requires); repeatable
  --redo REF           Force redoing this module even without changes (in apps,
                       build only it); repeatable
  --force              Delete the work_dir and start over from the base (full copy)

Module: <layer>/<partition>/<module name>/ (names with spaces are accepted). Layers: port/ (base,
every device), platforms/<platform>/port/, the device of INHERITS= and devices/<device>/port/; a
later layer replaces a module with the same partition/name. Module scripts reach the repository
with HYOS_ROOT_DIR (any layer depth).
  module.conf   PRIORITY=<integer> (lowest first; without PRIORITY, runs last), AFTER=<ref>, BEFORE=<ref> (one
                reference per line, repeatable), DESCRIPTION=, ENABLED=true|false,
                DEVICES=<devices>, PLATFORMS=<platforms> (empty = all). <ref> is
                "partition/name" or just "name" (same partition).
                VENDOR_BASES=lineage: only with these vendor bases (the source of "vendor"
                in the base file; only lineage since 29/11/2026).
                REQUIRES=<KEY>=<value>[|<value>...] ...: only for devices whose device.conf has
                that value (all listed keys must match; an unset key matches nothing), for
                hardware a platform module needs (NFC_CHIP=slsi, HAPTICS=cs40l25, AB=virtual).
                DONOR=<codename> matches the platform's HyperOS donor (DEVICE of HYPEROS_CONFIG), for a
                module made for one donor ROM (REQUIRES=DONOR=mist).
                SIGN=true|false: sign with the project key every APK and JAR that the module
                adds or changes in any partition (scripts/sign_apk.sh; default true).
                BLOBS=<devices>: blob sources of blobs/<device>/ (files from other devices' HyperOS
                ROMs, scripts/blobs.sh) the module uses: blobs in place (recipe and SHA-256) are used
                as they are, missing ones are downloaded on this machine (HYOS_BLOBS_MODE=remote:
                GitHub Actions), only the listed files extracted and stored with their SHA-256 in
                out/blobs/<device>/ before apply.sh and compile.sh; their recipe is part of the module
                hash.
  files/        Tree copied over the partition root.
  remove.txt    One path per line, relative to the partition root, to delete.
  props.txt     "key=value" to set or "-key" to remove, applied to the partition's
                main build.prop; "@path/other.prop" changes the target file for the
                following lines. ${HYOS_DEV_<KEY>} and ${HYOS_PLAT_<KEY>} expand to the
                device.conf/platform.conf value (an unset key fails).
  fs_config.txt and file_contexts.txt  Lines that replace or add entries.
  compile.sh    apps stage: builds APK/JAR in HYOS_BUILD_DIR (cleaned when the module
                changes) and leaves the results in HYOS_OUTPUT_DIR/<partition>/<path>,
                installed into the work_dir; reads the partitions in HYOS_PORT_DIR.
                Every .apk and .jar left in HYOS_OUTPUT_DIR is aligned and signed with the
                project key (security/, HYOS_SIGN_KEY), unless SIGN=false; HYOS_SIGN_APK points
                to scripts/sign_apk.sh (for example, cert-hex to embed the certificate).
  apply.sh      Run last (bash), with HYOS_PARTITION_DIR, HYOS_MODULE_DIR,
                HYOS_PORT_DIR, HYOS_BUILD_DIR (the module's build directory, cleaned
                when it changes), HYOS_DEVICE and the device.conf/platform.conf keys as
                HYOS_DEV_<KEY> and HYOS_PLAT_<KEY>. Whatever it changes in the partitions is
                detected automatically; it must not edit the fs_config/file_context.
  The output of apply.sh and compile.sh goes to <output>/state/mod/<id>/apply.log and
  compile.log and to the run logs (out/logs/), not to the terminal; a failure prints the
  end of the module's log.
EOF
}

action=build modules="$ROOT/port" modules_given=false base_conf='' extract="$HYOS_OUT_DIR/extract" output='' device=y2s force=false
only=() redo=()
if [[ $# -gt 0 && ( $1 == build || $1 == plan || $1 == base || $1 == patches || $1 == apps ) ]]; then action=$1; shift; fi
while [[ $# -gt 0 ]]; do
    option=$1; shift
    case $option in
        --help|-h) help; exit 0 ;;
        --force) force=true; continue ;;
        --modules|--base|--extract|--output|--device|--only|--redo) ;;
        *) fail "Unknown option: $option" ;;
    esac
    [[ $# -gt 0 && -n $1 ]] || fail "Provide a value for $option."
    case $option in
        --modules) modules=$1 modules_given=true ;;
        --base) base_conf=$1 ;;
        --extract) extract=$1 ;;
        --output) output=$1 ;;
        --device) device=$1 ;;
        --only) only+=("$1") ;;
        --redo) redo+=("$1") ;;
    esac
    shift
done
hyos_check_dependencies port "$action"
hyos_load_device "$device" || fail "Invalid device: $device"
[[ -d $modules ]] || fail "Modules root not found: $modules"
modules=$(readlink -f -- "$modules")
base_conf=${base_conf:-"$ROOT/$HYOS_PLAT_PORT_CONFIG"}
[[ -f $base_conf ]] || fail "Base not found: $base_conf"
output=${output:-"$HYOS_OUT_DIR/port/$device"}
# apply.sh runs from each module's directory. Normalize the destination
# before exporting HYOS_PORT_DIR/HYOS_PARTITION_DIR so that a relative --output
# does not end up pointing inside the module.
output=$(readlink -m -- "$output")

trim() { local s=$1; s=${s#"${s%%[![:space:]]*}"}; s=${s%"${s##*[![:space:]]}"}; printf '%s' "$s"; }
# Vendor base (lineage) from the base file; filters modules with VENDOR_BASES=.
vendor_base=$(sed -n "s/^[[:space:]]*vendor[[:space:]]*=[[:space:]]*\([a-z]*\).*/\1/p" "$base_conf" 2>/dev/null | tail -1)

# --- Reading the modules ---------------------------------------------------------
# Parallel indexes: M_PART, M_NAME, M_DIR, M_PRIO, M_DESC; dependencies in
# M_AFTER/M_BEFORE as text with one reference per line.
# Without PRIORITY the module goes to the end: a value above any valid priority
# (AFTER/BEFORE dependencies still apply).
NO_PRIO=2147483647
prio_label() { if (( $1 == NO_PRIO )); then printf 'no priority'; else printf '%s' "$1"; fi; }
M_PART=() M_NAME=() M_DIR=() M_PRIO=() M_DESC=() M_AFTER=() M_BEFORE=() M_SIGN=() M_BLOBS=()
declare -A KEY2ID=() DISABLED=() KEYDIR=() KEYLAYER=()
# Layers (docs/porting.md): base (port/), platform (platforms/<platform>/port/) and device
# (devices/<device>/port/, after the inherited device of INHERITS=), all ordered together by
# priority. A module of a later layer replaces the one with the same partition/name of an earlier
# layer. --modules uses only that root.
LAYERS=("base:$modules")
if ! $modules_given; then
    [[ ! -d $HYOS_PLATFORM_DIR/port ]] || LAYERS+=("platform:$HYOS_PLATFORM_DIR/port")
    while IFS= read -r ldir; do
        [[ -z $ldir || ! -d $ldir/port ]] || LAYERS+=("device ${ldir##*/}:$ldir/port")
    done <<< "$HYOS_DEVICE_LAYERS"
fi
# requires_match "KEY=a|b KEY2=c": every key of device.conf (HYOS_DEV_<KEY>) has one of the values. DONOR is the
# codename of the platform's HyperOS donor (DEVICE of HYPEROS_CONFIG), for modules made for one donor ROM (27/12/2026:
# the Exynos 9611 tries rodin after mist).
requires_match() {
    local pair var val
    for pair in $1; do
        if [[ ${pair%%=*} == DONOR ]]; then
            val=$(hyos_donor_value DEVICE) || return 1
        else
            var="HYOS_DEV_${pair%%=*}"
            val=${!var:-}
        fi
        [[ -n $val && "|${pair#*=}|" == *"|$val|"* ]] || return 1
    done
    return 0
}
for layer in "${LAYERS[@]}"; do
    lroot=${layer#*:}
    while IFS= read -r -d '' dir; do
        rel=${dir#"$lroot"/}
        part=${rel%%/*} name=${rel#*/}
        [[ $part != "$rel" && $name != */* ]] || continue
        [[ -z ${KEYDIR[$rel]+x} ]] || info "Module \"$rel\": ${layer%%:*} layer replaces ${KEYLAYER[$rel]}."
        KEYDIR[$rel]=$dir KEYLAYER[$rel]=${layer%%:*}
    done < <(find "$lroot" -mindepth 2 -maxdepth 2 -type d -print0 | LC_ALL=C sort -z)
done
while IFS= read -r -d '' rel; do
    [[ -n $rel ]] || continue
    dir=${KEYDIR[$rel]}
    part=${rel%%/*} name=${rel#*/}
    conf="$dir/module.conf"
    prio=$NO_PRIO desc='' enabled=true devices='' platforms='' vendor_bases='' requires='' after='' before='' sign=true blobs=''
    if [[ -f $conf ]]; then
        lineno=0
        while IFS= read -r line || [[ -n $line ]]; do
            lineno=$((lineno + 1))
            line=$(trim "$line")
            [[ -z $line || $line == \#* ]] && continue
            [[ $line == *=* ]] || fail "$conf:$lineno: line without '=': $line"
            key=$(trim "${line%%=*}") value=$(trim "${line#*=}")
            value=${value#\"}; value=${value%\"}
            case $key in
                PRIORITY) [[ $value =~ ^-?[0-9]+$ ]] || fail "$conf:$lineno: PRIORITY must be an integer"
                    (( ${#value} <= 9 )) || fail "$conf:$lineno: PRIORITY out of range (up to 9 digits)"; prio=$value ;;
                AFTER) [[ -n $value ]] && after+="$value"$'\n' ;;
                BEFORE) [[ -n $value ]] && before+="$value"$'\n' ;;
                DESCRIPTION) desc=$value ;;
                ENABLED) [[ $value == true || $value == false ]] || fail "$conf:$lineno: ENABLED must be true or false"; enabled=$value ;;
                DEVICES) devices=$value ;;
                PLATFORMS) platforms=$value ;;
                VENDOR_BASES) vendor_bases=$value ;;
                REQUIRES) [[ $value =~ ^[A-Z][A-Z0-9_]*=[^[:space:]]+( [A-Z][A-Z0-9_]*=[^[:space:]]+)*$ ]] ||
                    fail "$conf:$lineno: REQUIRES must be KEY=value pairs separated by spaces"; requires=$value ;;
                SIGN) [[ $value == true || $value == false ]] || fail "$conf:$lineno: SIGN must be true or false"; sign=$value ;;
                BLOBS) [[ $value =~ ^[a-z0-9_]+( [a-z0-9_]+)*$ ]] || fail "$conf:$lineno: BLOBS must be blob device names separated by spaces"
                    for b in $value; do [[ -f $ROOT/blobs/$b/device-blob.conf ]] || fail "$conf:$lineno: no blobs/$b/device-blob.conf"; done
                    blobs=$value ;;
                *) fail "$conf:$lineno: unknown key: $key" ;;
            esac
        done < "$conf"
    fi
    key="$part/$name"
    if [[ $enabled == false ]] || { [[ -n $devices ]] && [[ " $devices " != *" $device "* ]]; } ||
       { [[ -n $platforms ]] && [[ " $platforms " != *" $HYOS_DEV_PLATFORM "* ]]; } ||
       { [[ -n $vendor_bases ]] && [[ " $vendor_bases " != *" $vendor_base "* ]]; } ||
       ! requires_match "$requires"; then
        DISABLED[$key]=1
        continue
    fi
    KEY2ID[$key]=${#M_PART[@]}
    M_PART+=("$part") M_NAME+=("$name") M_DIR+=("$dir") M_PRIO+=("$prio") M_DESC+=("$desc")
    M_AFTER+=("$after") M_BEFORE+=("$before") M_SIGN+=("$sign") M_BLOBS+=("$blobs")
done < <(printf '%s\0' "${!KEYDIR[@]}" | LC_ALL=C sort -z)
count=${#M_PART[@]}

# Reference "partition/name" or "name" (in the partition of the citing module).
resolve() { # resolve REF CITING_PARTITION -> id or empty (disabled); fails if it does not exist
    local ref=$1 key
    if [[ $ref == */* ]]; then key=$ref; else key="$2/$ref"; fi
    if [[ -n ${KEY2ID[$key]+x} ]]; then printf '%s' "${KEY2ID[$key]}"; return; fi
    [[ -n ${DISABLED[$key]+x} ]] && return 0
    return 1
}

# --- Graph and sorting (Kahn, ties broken by priority, partition and name) --------
declare -A EDGE=()
INDEG=() SUCC=()
for (( i = 0; i < count; i++ )); do INDEG[i]=0; SUCC[i]=''; done
add_edge() { # add_edge FROM TO
    [[ -z ${EDGE["$1>$2"]+x} ]] || return 0
    EDGE["$1>$2"]=1; SUCC[$1]+="$2 "; INDEG[$2]=$(( INDEG[$2] + 1 ))
}
for (( i = 0; i < count; i++ )); do
    for kind in AFTER BEFORE; do
        if [[ $kind == AFTER ]]; then refs=${M_AFTER[i]}; else refs=${M_BEFORE[i]}; fi
        while IFS= read -r ref; do
            [[ -n $ref ]] || continue
            j=$(resolve "$ref" "${M_PART[i]}") || fail "Module \"${M_PART[i]}/${M_NAME[i]}\": $kind \"$ref\" does not exist."
            if [[ -z $j ]]; then
                info "Warning: \"${M_PART[i]}/${M_NAME[i]}\": $kind \"$ref\" is disabled; dependency ignored."
                continue
            fi
            (( j != i )) || fail "Module \"${M_PART[i]}/${M_NAME[i]}\" depends on itself."
            if [[ $kind == AFTER ]]; then add_edge "$j" "$i"; else add_edge "$i" "$j"; fi
        done <<< "$refs"
    done
done

# --only: keeps the requested modules and everything they require to run before (AFTER).
if (( ${#only[@]} )); then
    declare -A KEEP=()
    stack=()
    for ref in "${only[@]}"; do
        j=$(resolve "$ref" '') || fail "--only \"$ref\" does not exist (use partition/name)."
        [[ -n $j ]] || fail "--only \"$ref\" is disabled."
        stack+=("$j")
    done
    while (( ${#stack[@]} )); do
        j=${stack[-1]}; unset 'stack[-1]'
        [[ -z ${KEEP[$j]+x} ]] || continue
        KEEP[$j]=1
        while IFS= read -r ref; do
            [[ -n $ref ]] || continue
            k=$(resolve "$ref" "${M_PART[j]}") && [[ -n $k ]] && stack+=("$k")
        done <<< "${M_AFTER[j]}"
    done
fi

# Effective priority: a prerequisite (AFTER/BEFORE) inherits the lowest priority of
# whoever depends on it, so it runs right before and does not delay the dependent.
# Modules without PRIORITY and without dependents stay at the end.
EFF=()
for (( i = 0; i < count; i++ )); do EFF[i]=${M_PRIO[i]}; done
for (( pass = 0; pass <= count; pass++ )); do
    changed=0
    for edge in "${!EDGE[@]}"; do
        from=${edge%>*} to=${edge#*>}
        if (( EFF[to] < EFF[from] )); then EFF[from]=${EFF[to]}; changed=1; fi
    done
    (( changed )) || break
done

ORDER=()
declare -A DONE=()
for (( n = 0; n < count; n++ )); do
    best=''
    for (( i = 0; i < count; i++ )); do
        [[ -z ${DONE[$i]+x} && ${INDEG[i]} -eq 0 ]] || continue
        if [[ -z $best ]] || (( EFF[i] < EFF[best] )) || { (( EFF[i] == EFF[best] )) && (( M_PRIO[i] < M_PRIO[best] )); } ||
            { (( EFF[i] == EFF[best] && M_PRIO[i] == M_PRIO[best] )) && [[ "${M_PART[i]}/${M_NAME[i]}" < "${M_PART[best]}/${M_NAME[best]}" ]]; }; then
            best=$i
        fi
    done
    if [[ -z $best ]]; then
        cyc=()
        for (( i = 0; i < count; i++ )); do [[ -n ${DONE[$i]+x} ]] || cyc+=("${M_PART[i]}/${M_NAME[i]}"); done
        fail "Circular dependency between: $(printf '"%s" ' "${cyc[@]}")"
    fi
    DONE[$best]=1
    for s in ${SUCC[best]}; do INDEG[s]=$(( INDEG[s] - 1 )); done
    if (( ${#only[@]} == 0 )) || [[ -n ${KEEP[$best]+x} ]]; then ORDER+=("$best"); fi
done

# The application order goes to the terminal for `plan` (also ./build.sh --dry-run); the other actions write it
# only to the run logs and print one line (02/01/2027, owner's request: every port stage printed the ~105 modules).
plan_lines=("Application order (${#ORDER[@]} modules, device $device):")
n=0
for i in "${ORDER[@]}"; do
    n=$((n + 1))
    label=$(prio_label "${M_PRIO[i]}"); (( EFF[i] == M_PRIO[i] )) || label+=", inherited ${EFF[i]}"
    plan_lines+=("  $n. [$label] ${M_PART[i]}/${M_NAME[i]}${M_DESC[i]:+ — ${M_DESC[i]}}")
done
if [[ $action == plan ]]; then
    printf '%s\n' "${plan_lines[@]}" >&2
    exit 0
fi
while IFS= read -r f; do printf '%s\n' "${plan_lines[@]}" >> "$f"; done < <(run_logs)
info "Application order: ${#ORDER[@]} modules, device $device (list in the log; scripts/port.sh plan prints it)"

# --- Base: each partition comes from an extraction (scripts/port.conf) ------------
declare -A BASE=()
while IFS= read -r line || [[ -n $line ]]; do
    line=$(trim "$line")
    [[ -z $line || $line == \#* ]] && continue
    [[ $line == *=* ]] || fail "$base_conf: invalid line: $line"
    part=$(trim "${line%%=*}") src=$(trim "${line#*=}")
    case $src in
        hyperos|lineage) BASE[$part]=$src ;;
        *) fail "$base_conf: invalid source for $part: $src (use hyperos or lineage)" ;;
    esac
done < "$base_conf"
(( ${#BASE[@]} )) || fail "$base_conf does not define any partition."
# The device declares the partitions the port may change (device.conf PARTITIONS).
for part in "${!BASE[@]}"; do
    [[ " $HYOS_DEV_PARTITIONS " == *" $part "* ]] ||
        fail "$base_conf: partition $part is not in PARTITIONS of devices/$device/device.conf."
done
for i in "${ORDER[@]}"; do
    [[ -n ${BASE[${M_PART[i]}]+x} ]] || fail "Module \"${M_PART[i]}/${M_NAME[i]}\": partition without a source in $base_conf."
done

# A single extraction per source: HyperOS (donor) and the LineageOS 24.0 vendor of the device
# (VENDOR_CODENAME in devices/<device>/device.conf; y2s and y2slte share the y2s one).
pick() { # pick PATTERN DESCRIPTION
    local -a found=()
    shopt -s nullglob; found=($1); shopt -u nullglob
    (( ${#found[@]} == 1 )) || fail "Expected exactly one $2 extraction ($1); found: ${#found[@]}."
    printf '%s' "${found[0]}"
}
declare -A SRC_DIR=()
for part in "${!BASE[@]}"; do
    case ${BASE[$part]} in
        # HyperOS donor of the platform (HYPEROS_CONFIG in platform.conf).
        hyperos) [[ -n ${SRC_DIR[hyperos]:-} ]] || SRC_DIR[hyperos]=$(hyos_donor_dir "$extract") || exit 1 ;;
        # LineageOS vendor base (scripts/lineage_vendor.sh).
        lineage) vv=$(hyos_catalog VENDOR_VERSION) || exit 1
            SRC_DIR[lineage]=${SRC_DIR[lineage]:-$(pick "$extract/lineage/$HYOS_DEV_VENDOR_CODENAME/$vv" "LineageOS $vv (scripts/lineage_vendor.sh)")} ;;
    esac
done


# --- Application -----------------------------------------------------------------
# Logical root of each partition in file_context paths: /system (system-as-root
# uses "/") and /<partition> for the others.
ctx_prefix() { if [[ $1 == system ]]; then printf ''; else printf '/%s' "$1"; fi; }
# fs_config key: relative to the image root for system (system-as-root) and prefixed
# with the partition name for the others (vendor/bin/..., product/etc/...).
fs_key() { if [[ $1 == system ]]; then printf '%s' "$2"; else printf '%s/%s' "$1" "$2"; fi; }
ctx_escape() { sed 's/[].[\\*^$+?(){}|]/\\&/g' <<< "$1"; }
# Context inherited from the closest ancestor already present in the file_context.
inherit_ctx() { # inherit_ctx PARTITION RELATIVE_PATH
    local part=$1 rel=$2 fc="$output/config/file_context-$1" prefix probe ctx
    prefix=$(ctx_prefix "$part")
    probe=$rel
    while :; do
        probe=$(dirname -- "$probe")
        [[ $probe == . ]] && probe=''
        ctx=$(P="$(ctx_escape "$prefix${probe:+/$probe}")" awk '$1 == ENVIRON["P"] { print $2; exit }' "$fc" 2>/dev/null || true)
        [[ -z $ctx ]] || { printf '%s' "$ctx"; return; }
        [[ -n $probe ]] || break
    done
    if [[ $part == system ]]; then printf 'u:object_r:system_file:s0'; else printf 'u:object_r:%s_file:s0' "$part"; fi
}
fs_set() { # fs_set FILE KEY LINE: replaces the line whose 1st column is KEY, or appends it
    local file=$1 key=$2 line=$3 tmp
    tmp=$(mktemp)
    K="$key" L="$line" awk 'BEGIN { done = 0; k = ENVIRON["K"]; l = ENVIRON["L"] } $1 == k { if (!done) print l; done = 1; next } { print } END { if (!done) print l }' "$file" > "$tmp"
    cat "$tmp" > "$file"; rm -f -- "$tmp"
}
fs_del() { # fs_del FILE KEY: removes the entry and those inside it (directory)
    local file=$1 key=$2 tmp
    tmp=$(mktemp)
    K="$key" awk 'BEGIN { k = ENVIRON["K"] } $1 != k && index($1, k "/") != 1' "$file" > "$tmp"
    cat "$tmp" > "$file"; rm -f -- "$tmp"
}
register() { # register PARTITION RELATIVE_PATH: fs_config and file_context of a new file
    local part=$1 rel=$2 path="$output/fs/$1/$2" mode uid=0 gid=0 fsc="$output/config/fs_config-$1" fc="$output/config/file_context-$1" key
    key=$(fs_key "$1" "$2")
    [[ $rel != *[[:space:]]* ]] || fail "Paths with spaces are not supported in fs_config: $part/$rel"
    if [[ -d $path && ! -L $path ]]; then mode=755
    elif [[ $rel == bin/* || $rel == */bin/* || $rel == xbin/* || $rel == */xbin/* ]]; then mode=755; gid=2000
    else mode=644; fi
    if [[ -f $fsc ]] && ! K="$key" awk 'BEGIN { k = ENVIRON["K"] } $1 == k { f = 1; exit } END { exit !f }' "$fsc"; then
        printf '%s %s %s %s capabilities=0x0\n' "$key" "$uid" "$gid" "$mode" >> "$fsc"
    fi
    if [[ -f $fc ]]; then
        local ckey
        ckey=$(ctx_escape "$(ctx_prefix "$part")/$rel")
        K="$ckey" awk 'BEGIN { k = ENVIRON["K"] } $1 == k { f = 1; exit } END { exit !f }' "$fc" || \
            printf '%s %s\n' "$ckey" "$(inherit_ctx "$part" "$rel")" >> "$fc"
    fi
}
main_prop() { # main build.prop of each partition
    case $1 in
        system) printf 'system/build.prop' ;;
        *) if [[ -f $output/fs/$1/etc/build.prop ]]; then printf 'etc/build.prop'; else printf 'build.prop'; fi ;;
    esac
}
set_prop() { # set_prop FILE LINE
    local file=$1 line=$2 key tmp
    [[ -f $file ]] || : > "$file"
    tmp=$(mktemp)
    if [[ $line == -* ]]; then
        key=${line#-}
        K="$key" awk 'BEGIN { k = ENVIRON["K"] } index($0, k "=") != 1' "$file" > "$tmp"
    else
        key=${line%%=*}
        K="$key" L="$line" awk 'BEGIN { d = 0; k = ENVIRON["K"]; l = ENVIRON["L"] } index($0, k "=") == 1 { if (!d) print l; d = 1; next } { print } END { if (!d) print l }' "$file" > "$tmp"
    fi
    cat "$tmp" > "$file"; rm -f -- "$tmp"
}

# Configuration operations recorded per module (state/mod/<id>/ops), to
# regenerate config/ without reapplying the kept modules:
#   R<TAB>partition<TAB>path          register a new file
#   S<TAB>file<TAB>key<TAB>line       replace/append an entry
#   D<TAB>file<TAB>key                remove an entry (and those inside it)
CUR_OPS='' CUR_TOUCHED=''
op_register() { register "$1" "$2"; printf 'R\t%s\t%s\n' "$1" "$2" >> "$CUR_OPS"; }
op_set() { fs_set "$output/config/$1" "$2" "$3"; printf 'S\t%s\t%s\t%s\n' "$1" "$2" "$3" >> "$CUR_OPS"; }
op_del() { [[ -f $output/config/$1 ]] || return 0; fs_del "$output/config/$1" "$2"; printf 'D\t%s\t%s\n' "$1" "$2" >> "$CUR_OPS"; }
replay_ops() { # replay_ops FILE
    local kind a b c
    while IFS=$'\t' read -r kind a b c; do
        case $kind in
            R) register "$a" "$b" ;;
            S) fs_set "$output/config/$a" "$b" "$c" ;;
            D) [[ -f $output/config/$a ]] && fs_del "$output/config/$a" "$b" ;;
        esac
    done < "$1"
}
touch_path() { printf '%s\t%s\n' "$1" "$2" >> "$CUR_TOUCHED"; }
snapshot() { (cd -- "$output/fs" && find . -mindepth 1 -printf '%P\t%y\t%s\t%T@\t%l\n') | LC_ALL=C sort > "$1"; }

# --- Incremental state -----------------------------------------------------------
# out/port/<device>/
#   fs/<partition>/     work_dir reused between runs
#   config/             fs_config and file_context, regenerated in the patches stage
#                       (base + operations recorded by each module)
#   build/<id>/         the module's build directory (APK/JAR); build/<id>/out/ is
#                       what the apps stage installs into the work_dir
#   state/base/<p>.id   identity of each partition's base
#   state/full          the base changed: the next patches stage reapplies everything
#   state/incomplete    patches/apps interrupted: the base stage recopies everything
#   state/applied       ids of the applied modules, in order
#   state/mod/<id>/     key, hash, touched (partition<TAB>path), ops, ops-apps,
#                       apps (hash of the module whose compile.sh was installed), manifest
state="$output/state"
mod_id() { printf '%s' "$1" | sha256sum | cut -c1-16; }
# Fast SHA-256 of the module directory: path, type, mode, size, date and
# link target (without reading the contents). A content change with the same size and
# the same date is not detected; "touch" on the file forces a redo.
dir_hash() { (cd -- "$1" && find . -printf '%P\t%y\t%m\t%s\t%T@\t%l\n' | LC_ALL=C sort | sha256sum | cut -c1-64); }
# device.conf/platform.conf keys a module uses (HYOS_DEV_<KEY>/HYOS_PLAT_<KEY> in its text files)
# with their values: part of its hash, so changing a value in device.conf redoes only those modules.
conf_keys_hash() {
    local k
    { grep -rhoIE 'HYOS_(DEV|PLAT)_[A-Z0-9_]+' -- "$1" 2>/dev/null || true; } | LC_ALL=C sort -u | \
        while IFS= read -r k; do printf '%s=%s\n' "$k" "${!k-<unset>}"; done
}
# expand_conf_keys TEXT FILE: replaces ${HYOS_DEV_<KEY>} and ${HYOS_PLAT_<KEY>} (props.txt) with
# the values of device.conf/platform.conf; an unset key fails, naming the file.
expand_conf_keys() {
    local text=$1 out='' k
    while [[ $text =~ ^(.*)\$\{(HYOS_(DEV|PLAT)_[A-Z0-9_]+)\}(.*)$ ]]; do
        k=${BASH_REMATCH[2]}
        [[ -n ${!k+x} ]] || fail "$2: \${$k} is not set (add ${k#HYOS_*_} to device.conf or platform.conf)."
        out="${!k}${BASH_REMATCH[4]}$out" text=${BASH_REMATCH[1]}
    done
    [[ $text != *'${HYOS_'* ]] || fail "$2: invalid key reference in: $1"
    printf '%s' "$text$out"
}
base_id() { # base_id PARTITION: changes when the source extraction is redone
    local src=${SRC_DIR[${BASE[$1]}]} f
    {
        printf '%s\n%s\n' "${BASE[$1]}" "$src"
        stat -c '%i %Y' -- "$src/fs/$1"
        for f in fs_config file_context; do [[ -f $src/config/$f-$1 ]] && stat -c '%n %s %Y' -- "$src/config/$f-$1"; done
    } | sha256sum | cut -c1-64
}
# Signing key identity (scripts/sign_apk.sh key-id): part of the hash of the
# modules with SIGN=true, so that changing the key re-signs and rebuilds what it affects.
# HYOS_SIGN_TOOL replaces the tool (used only by the tests, with a mock).
SIGN_TOOL=${HYOS_SIGN_TOOL:-"$ROOT/scripts/sign_apk.sh"}
SIGN_ID=$("$SIGN_TOOL" key-id 2>/dev/null || echo no-key)
NEWID=() NEWHASH=()
for i in "${ORDER[@]}"; do
    NEWID+=("$(mod_id "${M_PART[i]}/${M_NAME[i]}")")
    if [[ ${M_SIGN[i]} == true ]]; then NEWHASH+=("$(printf '%s sign %s' "$(dir_hash "${M_DIR[i]}")" "$SIGN_ID" | sha256sum | cut -c1-64)")
    else NEWHASH+=("$(dir_hash "${M_DIR[i]}")"); fi
    keys=$(conf_keys_hash "${M_DIR[i]}")
    [[ -z $keys ]] || NEWHASH[-1]=$(printf '%s\n%s\n' "${NEWHASH[-1]}" "$keys" | sha256sum | cut -c1-64)
    # BLOBS= (06/12/2026): the recipe of each blob device (device-blob.conf and the file list).
    for b in ${M_BLOBS[i]}; do
        NEWHASH[-1]=$(printf '%s\nblobs %s %s\n' "${NEWHASH[-1]}" "$b" "$(bash "$ROOT/scripts/blobs.sh" id "$b" 2>/dev/null)" | sha256sum | cut -c1-64)
    done
    if [[ ${M_PART[i]}/${M_NAME[i]} == 'vendor/LineageOS' ]]; then
        # bootctl/ part: a new boot control HAL publication or recipe invalidates the install.
        bootctl_hash=$({
            sha256sum "$ROOT/scripts/bootctl_build.sh" "$ROOT/configs/bootctl/CMakeLists.txt" \
                "$ROOT"/patches/bootctl/*.patch
            if [[ -f ${HYOS_BOOTCTL_OUTPUT_DIR:-$HYOS_OUT_DIR/bootctl/$device}/current/SHA256SUMS ]]; then
                cat "${HYOS_BOOTCTL_OUTPUT_DIR:-$HYOS_OUT_DIR/bootctl/$device}/current/SHA256SUMS"
            fi
            # fingerprint/ and vibrator/ parts (02/12/2026): the HyOS990 HAL sources and recipes.
            sha256sum "$ROOT/scripts/fingerprint_hal_build.sh" "$ROOT/configs/fingerprint-hal/CMakeLists.txt" \
                "$ROOT/scripts/vibrator_build.sh" "$ROOT/configs/vibrator/CMakeLists.txt"
            dir_hash "$ROOT/modules/exynos990/fingerprint"
            dir_hash "$ROOT/modules/exynos990/vibrator"
        } | sha256sum)
        NEWHASH[-1]=$(printf '%s\n%s\n' "${NEWHASH[-1]}" "$bootctl_hash" | sha256sum | cut -c1-64)
    fi
    if [[ ${M_PART[i]}/${M_NAME[i]} == 'vendor/AIDL graphics' ]]; then
        graphics_hash=$({
            sha256sum "$ROOT/scripts/graphics_build.sh" "$ROOT/configs/graphics/CMakeLists.txt" "$ROOT/scripts/dependencies.sh"
            dir_hash "$ROOT/modules/exynos990/graphics_aidl"
            if [[ -f ${HYOS_GRAPHICS_OUTPUT_DIR:-$HYOS_OUT_DIR/graphics/$device}/current/SHA256SUMS ]]; then
                cat "${HYOS_GRAPHICS_OUTPUT_DIR:-$HYOS_OUT_DIR/graphics/$device}/current/SHA256SUMS"
            fi
        } | sha256sum)
        NEWHASH[-1]=$(printf '%s\n%s\n' "${NEWHASH[-1]}" "$graphics_hash" | sha256sum | cut -c1-64)
    fi
    if [[ ${M_PART[i]}/${M_NAME[i]} == 'vendor/Xiaomi MIVI camera' ]]; then
        # 06/12/2026: the adapter sources and the stack recipes (before, a change only there kept
        # the old compile.sh result).
        micam_hash=$({
            sha256sum "$ROOT/scripts/micam_adapter_build.sh" "$ROOT/scripts/micam_stack.sh" "$ROOT/scripts/micam_graphs.pl" \
                "$ROOT/configs/micam-adapter/CMakeLists.txt"
            dir_hash "$ROOT/modules/exynos990/micam_adapter"
        } | sha256sum)
        NEWHASH[-1]=$(printf '%s\n%s\n' "${NEWHASH[-1]}" "$micam_hash" | sha256sum | cut -c1-64)
    fi
done
# --redo: forced modules (resolved as "partition/name").
declare -A REDO=()
for ref in "${redo[@]}"; do
    j=$(resolve "$ref" '') || fail "--redo \"$ref\" does not exist (use partition/name)."
    [[ -n $j ]] || fail "--redo \"$ref\" is disabled."
    REDO[$(mod_id "${M_PART[j]}/${M_NAME[j]}")]=1
done

# --- base stage: copy of the base, only for partitions whose extraction changed ----
stage_base() {
    local part src id dir
    if $force; then info "Deleting $output (--force)"; rm -rf -- "$output"; fi
    mkdir -p -- "$output/fs" "$output/config" "$output/build" "$state/base" "$state/mod"
    if [[ -e $state/incomplete ]]; then
        info "Previous patches/apps run was interrupted: the base will be recopied."
        rm -rf -- "${output:?}/fs" "$state/base" "$state/applied"
        mkdir -p -- "$output/fs" "$state/base"
        rm -f -- "$state/incomplete"
        touch -- "$state/full"
    fi
    for part in "${!BASE[@]}"; do
        src=${SRC_DIR[${BASE[$part]}]}
        [[ -d $src/fs/$part ]] || fail "Partition $part missing in $src/fs."
        id=$(base_id "$part")
        if [[ -d $output/fs/$part && -f $state/base/$part.id && $(< "$state/base/$part.id") == "$id" ]]; then
            info "- Base: $part kept (extraction unchanged)"
            continue
        fi
        info "- Base: $part <- ${BASE[$part]} (${src#"$HYOS_OUT_DIR"/}), full copy"
        rm -rf -- "${output:?}/fs/$part"
        # Progress bar from the destination size (progress.sh dir mode).
        hyos_progress "Copying $part" "$(du -sb -- "$src/fs/$part" | cut -f1)" dir "$output/fs/$part" -- \
            cp -a -- "$src/fs/$part" "$output/fs/$part" || fail "Failed to copy the base of $part."
        printf '%s\n' "$id" > "$state/base/$part.id"
        touch -- "$state/full"
    done
    for dir in "$output"/fs/*; do
        [[ -d $dir ]] || continue
        part=${dir##*/}
        [[ -n ${BASE[$part]+x} ]] && continue
        info "- Partition $part not in scripts/port.conf: removed from the work_dir"
        rm -rf -- "$dir" "$state/base/$part.id"; touch -- "$state/full"
    done
}

require_base() {
    local part
    [[ ! -e $state/incomplete ]] || fail 'Previous run was interrupted; run the base stage first (./build.sh base).'
    for part in "${!BASE[@]}"; do
        [[ -d $output/fs/$part && -f $state/base/$part.id && $(< "$state/base/$part.id") == "$(base_id "$part")" ]] || \
            fail "Base of $part missing or outdated in $output; run the base stage first (./build.sh base)."
    done
}

# --- patches stage: incremental module application --------------------------------
overlap() { # overlap FILE_A FILE_B: some path of A equals, contains or is inside one of B
    awk -F'\t' 'NR == FNR { a[$1 "\t" $2] = 1; next }
        { split($2, s, "/"); k = $1 "\t"; path = ""
          for (i = 1; i in s; i++) { path = path (i > 1 ? "/" : "") s[i]; if ((k path) in a) { found = 1; exit } }
          for (x in a) if (index(x, k $2 "/") == 1) { found = 1; exit } }
        END { exit !found }' "$1" "$2"
}
restore_path() { # restore_path PARTITION PATH: brings the path back to the base state
    local base="${SRC_DIR[${BASE[$1]}]}/fs/$1/$2" work="$output/fs/$1/$2"
    rm -rf -- "$work"
    if [[ -e $base || -L $base ]]; then
        mkdir -p -- "$(dirname -- "$work")"
        cp -a -- "$base" "$work"
    fi
}

stage_patches() {
    local -a PREV=()
    local p=0 k id mdir part rel rolled moved n i
    require_base
    touch -- "$state/incomplete"
    [[ -f $state/applied ]] && mapfile -t PREV < "$state/applied"
    # Kept prefix: same position, same module, same hash (and unchanged base).
    if [[ ! -e $state/full ]]; then
        while (( p < ${#PREV[@]} && p < ${#ORDER[@]} )); do
            [[ -z ${REDO[${NEWID[p]}]+x} && ${PREV[p]} == "${NEWID[p]}" && -f $state/mod/${PREV[p]}/hash &&
               $(< "$state/mod/${PREV[p]}/hash") == "${NEWHASH[p]}" ]] || break
            p=$((p + 1))
        done
    fi
    # Undoing from the base the paths of the modules from p onwards also erases changes by
    # earlier modules on the same paths: those modules join the reapplication.
    if (( p < ${#PREV[@]} )); then
        rolled=$(mktemp)
        while :; do
            : > "$rolled"
            for (( k = p; k < ${#PREV[@]}; k++ )); do
                [[ -f $state/mod/${PREV[k]}/touched ]] && cat -- "$state/mod/${PREV[k]}/touched" >> "$rolled"
            done
            moved=false
            for (( k = 0; k < p; k++ )); do
                if [[ -s $state/mod/${PREV[k]}/touched ]] && overlap "$rolled" "$state/mod/${PREV[k]}/touched"; then
                    p=$k; moved=true; break
                fi
            done
            $moved || break
        done
        rm -f -- "$rolled"
    fi
    info "Modules kept unchanged: $p; to redo: $(( ${#ORDER[@]} - p ))."
    for (( k = ${#PREV[@]} - 1; k >= p; k-- )); do
        mdir="$state/mod/${PREV[k]}"
        [[ -f $mdir/touched ]] || continue
        while IFS=$'\t' read -r part rel; do
            [[ -n $part && -n $rel && -n ${BASE[$part]+x} ]] || continue
            restore_path "$part" "$rel"
        done < <(LC_ALL=C sort -u -r "$mdir/touched")
    done
    # State and build directories of redone modules or of modules that no longer exist.
    local -A KEEPID=()
    for (( k = 0; k < p; k++ )); do KEEPID[${NEWID[k]}]=1; done
    for mdir in "$state"/mod/*; do
        [[ -d $mdir ]] || continue
        id=${mdir##*/}
        [[ -n ${KEEPID[$id]+x} ]] && continue
        rm -rf -- "$mdir" "$output/build/$id"
    done
    # config/: base + operations of the kept modules (installed patches and apps).
    rm -rf -- "$output/config"; mkdir -p -- "$output/config"
    for part in "${!BASE[@]}"; do
        src=${SRC_DIR[${BASE[$part]}]}
        for f in fs_config file_context; do
            [[ -f $src/config/$f-$part ]] && cp -- "$src/config/$f-$part" "$output/config/$f-$part"
        done
    done
    : > "$state/applied"
    for (( k = 0; k < p; k++ )); do
        mdir="$state/mod/${NEWID[k]}"
        [[ -f $mdir/ops ]] && replay_ops "$mdir/ops"
        [[ -f $mdir/ops-apps ]] && replay_ops "$mdir/ops-apps"
        printf '%s\n' "${NEWID[k]}" >> "$state/applied"
    done
    n=0
    for i in "${ORDER[@]}"; do
        n=$((n + 1))
        (( n > p )) || continue
        apply_module "$i" "$((n - 1))"
        printf '%s\n' "${NEWID[n-1]}" >> "$state/applied"
    done
    rm -f -- "$state/full" "$state/incomplete"
    write_manifest
}

# fetch_blobs INDEX (29/12/2026): the BLOBS= of a module, before its apply.sh and its compile.sh. Blobs in
# place (recipe, and every stored file against the SHA256SUMS made when they were stored) go on as they
# are; otherwise the package is downloaded here, only the listed files extracted and stored with their
# SHA-256. Never --prune: the donor's full extraction (the clean base the modules patch) must stay.
# HYOS_BLOBS_MODE=remote: GitHub Actions instead.
fetch_blobs() {
    local b
    for b in ${M_BLOBS[$1]}; do
        bash "$ROOT/scripts/blobs.sh" fetch "$b" "--${HYOS_BLOBS_MODE:-local}" >&2 ||
            fail "blobs of \"$b\" (module \"${M_PART[$1]}/${M_NAME[$1]}\") unavailable."
    done
}

apply_module() { # apply_module INDEX POSITION: applies the patch parts of a module
    local i=$1 k=$2 part=${M_PART[$1]} name=${M_NAME[$1]} dir=${M_DIR[$1]} pdir="$output/fs/${M_PART[$1]}"
    local mdir="$state/mod/${NEWID[$2]}" bdir="$output/build/${NEWID[$2]}" rel src line target newdir d f dest before after path tpart trel context extra status
    local -a missing=()
    info "- [patches $((k + 1))/${#ORDER[@]}] $part/$name"
    rm -rf -- "$mdir" "$bdir"
    mkdir -p -- "$mdir" "$bdir"
    CUR_OPS="$mdir/ops" CUR_TOUCHED="$mdir/touched" mman="$mdir/manifest"
    : > "$CUR_OPS"; : > "$CUR_TOUCHED"
    printf '## %s/%s (priority: %s)\n' "$part" "$name" "$(prio_label "${M_PRIO[i]}")" > "$mman"
    if [[ -f $dir/remove.txt ]]; then
        while IFS= read -r rel || [[ -n $rel ]]; do
            rel=$(trim "$rel"); rel=${rel#/}
            [[ -z $rel || $rel == \#* ]] && continue
            [[ $rel != *..* ]] || fail "$dir/remove.txt: path with '..': $rel"
            if [[ -e $pdir/$rel || -L $pdir/$rel ]]; then
                rm -rf -- "${pdir:?}/$rel"
                printf 'removed %s\n' "$rel" >> "$mman"
            else
                info "  Warning: $part/$rel does not exist (remove.txt)."
            fi
            touch_path "$part" "$rel"
            op_del "fs_config-$part" "$(fs_key "$part" "$rel")"
            op_del "file_context-$part" "$(ctx_escape "$(ctx_prefix "$part")/$rel")"
        done < "$dir/remove.txt"
    fi
    if [[ -d $dir/files ]]; then
        while IFS= read -r -d '' src; do
            rel=${src#"$dir/files/"}
            if [[ -d $src && ! -L $src ]]; then mkdir -p -- "$pdir/$rel"
            else mkdir -p -- "$(dirname -- "$pdir/$rel")"; cp -a --remove-destination -- "$src" "$pdir/$rel"; fi
            touch_path "$part" "$rel"
            op_register "$part" "$rel"
            printf 'file %s\n' "$rel" >> "$mman"
        done < <(find "$dir/files" -mindepth 1 -print0 | LC_ALL=C sort -z)
    fi
    if [[ -f $dir/props.txt ]]; then
        target=$(main_prop "$part")
        while IFS= read -r line || [[ -n $line ]]; do
            line=$(trim "$line")
            [[ -z $line || $line == \#* ]] && continue
            if [[ $line == @* ]]; then
                target=${line#@}; target=${target#/}
                # @path is relative to the partition root: "@vendor/build.prop" in a vendor module would create
                # vendor/vendor/build.prop, which nothing reads (the M21s lost its Dalvik heap that way, 22/12/2026).
                [[ $part == system || $target != "$part"/* || -e $pdir/$target ]] || \
                    fail "$dir/props.txt: @$target is relative to the $part partition root (@${target#"$part"/}?)"
                continue
            fi
            [[ $line == -* || $line == *=* ]] || fail "$dir/props.txt: invalid line: $line"
            line=$(expand_conf_keys "$line" "$dir/props.txt")
            if [[ ! -e $pdir/$target ]]; then
                # New props file: creates the directories and registers everything in fs_config.
                newdir=$(dirname -- "$target") missing=()
                while [[ $newdir != . && ! -d $pdir/$newdir ]]; do missing=("$newdir" "${missing[@]}"); newdir=$(dirname -- "$newdir"); done
                mkdir -p -- "$(dirname -- "$pdir/$target")"; : > "$pdir/$target"
                for d in "${missing[@]}"; do touch_path "$part" "$d"; op_register "$part" "$d"; done
                op_register "$part" "$target"
            fi
            touch_path "$part" "$target"
            set_prop "$pdir/$target" "$line"
            printf 'prop %s: %s\n' "$target" "$line" >> "$mman"
        done < "$dir/props.txt"
    fi
    for f in fs_config file_contexts; do
        [[ -f $dir/$f.txt ]] || continue
        dest="fs_config-$part"; [[ $f == fs_config ]] || dest="file_context-$part"
        while IFS= read -r line || [[ -n $line ]]; do
            line=$(trim "$line")
            [[ -z $line || $line == \#* ]] && continue
            op_set "$dest" "${line%%[[:space:]]*}" "$line"
        done < "$dir/$f.txt"
    done
    if [[ -f $dir/apply.sh ]]; then
        fetch_blobs "$i"
        before=$(mktemp) after=$(mktemp)
        snapshot "$before"
        status=0
        ( cd -- "$dir" && HYOS_PARTITION_DIR=$pdir HYOS_MODULE_DIR=$dir HYOS_PORT_DIR="$output/fs" \
            HYOS_BUILD_DIR=$bdir HYOS_DEVICE=$device HYOS_EXTRACT_LINEAGE=${SRC_DIR[lineage]:-} HYOS_VENDOR_BASE=${BASE[vendor]:-} \
            HYOS_EXTRACT_HYPEROS=${SRC_DIR[hyperos]:-} HYOS_SIGN_APK="$SIGN_TOOL" bash "$dir/apply.sh" ) \
            > "$mdir/apply.log" 2>&1 < /dev/null || status=$?
        module_output "$mdir/apply.log" "apply.sh of $part/$name" "$status" || fail "apply.sh of \"$part/$name\" failed."
        snapshot "$after"
        record_tree_changes "$before" "$after"
        rm -f -- "$before" "$after"
        # An apply can propose image labels without editing the port state.
        for tpart in "${!BASE[@]}"; do
            [[ -f $bdir/context-overrides/$tpart.txt ]] || continue
            while read -r path context extra; do
                [[ -n $path && $path != \#* ]] || continue
                [[ $tpart == system || $path == "/$tpart" || $path == "/$tpart/"* ]] || fail 'Image context outside the partition.'
                [[ -z ${extra:-} && $context =~ ^u:object_r:[[:alnum:]_]+:s0$ ]] || fail 'Invalid generated image context.'
                op_set "file_context-$tpart" "$path" "$path $context"
            done < "$bdir/context-overrides/$tpart.txt"
        done
        printf 'apply.sh run\n' >> "$mman"
    fi
    LC_ALL=C sort -u -o "$CUR_TOUCHED" "$CUR_TOUCHED"
    printf '%s\n' "$part/$name" > "$mdir/key"
    [[ ${M_SIGN[i]} != true ]] || sign_apks "$CUR_TOUCHED" "$mman" "$output/fs"
    # The hash is written only at the end: a module interrupted midway is redone next time.
    printf '%s\n' "${NEWHASH[k]}" > "$mdir/hash"
}

# Signing with the project key (SIGN=true, default): applies to every APK and JAR that the
# module added or changed in any partition (files/, apply.sh, compile.sh); APK with
# v1+v2+v3, JAR with v1. Those no module touched keep their original signature.
sign_apks() { # sign_apks PARTITION_TAB_PATH_LIST MANIFEST ROOT
    local tpart trel file n=0
    while IFS=$'\t' read -r tpart trel; do
        file="$3/$tpart/$trel"
        [[ ($trel == *.apk || $trel == *.jar) && -f $file && ! -L $file ]] || continue
        "$SIGN_TOOL" sign "$file" 2>/dev/null || fail "Failed to sign $tpart/$trel."
        printf 'signed %s/%s\n' "$tpart" "$trel" >> "$2"
        n=$((n + 1))
    done < "$1"
    (( n == 0 )) || info "  $n APK/JAR signed with the project key."
}

# Changes made by scripts (apply.sh, compile.sh) in any partition: they go into
# touched and new/deleted files are registered/removed automatically.
record_tree_changes() { # record_tree_changes BEFORE AFTER
    local path tpart trel
    while IFS=$'\t' read -r path _; do
        [[ -n $path ]] || continue
        tpart=${path%%/*} trel=${path#*/}
        [[ $tpart != "$path" ]] || continue
        touch_path "$tpart" "$trel"
        if [[ -e $output/fs/$path || -L $output/fs/$path ]]; then
            awk -F'\t' -v p="$path" '$1 == p { f = 1; exit } END { exit !f }' "$1" || op_register "$tpart" "$trel"
        else
            op_del "fs_config-$tpart" "$(fs_key "$tpart" "$trel")"
            op_del "file_context-$tpart" "$(ctx_escape "$(ctx_prefix "$tpart")/$trel")"
        fi
    done < <(LC_ALL=C comm -3 "$1" "$2" | sed 's/^\t//' | LC_ALL=C sort -u -t$'\t' -k1,1)
}

# --- apps stage: APK/JAR build (compile.sh) ---------------------------------------
# compile.sh runs with HYOS_BUILD_DIR (cleaned first), HYOS_OUTPUT_DIR (= build/<id>/out,
# where it leaves the results as <partition>/<path>), HYOS_PORT_DIR and
# HYOS_PARTITION_DIR (input: partitions with the patches already applied), HYOS_MODULE_DIR and
# HYOS_DEVICE. Runs only when the module changed since the last install.
stage_apps() {
    local n=0 k i part name dir mdir bdir out before after status
    require_base
    local -a cur=()
    [[ -f $state/applied ]] && mapfile -t cur < "$state/applied"
    (( ${#cur[@]} == ${#ORDER[@]} )) || fail 'Patches outdated; run the patches stage first (./build.sh patches).'
    for (( k = 0; k < ${#ORDER[@]}; k++ )); do
        [[ ${cur[k]} == "${NEWID[k]}" && -f $state/mod/${NEWID[k]}/hash && $(< "$state/mod/${NEWID[k]}/hash") == "${NEWHASH[k]}" ]] || \
            fail 'Patches outdated; run the patches stage first (./build.sh patches).'
    done
    touch -- "$state/incomplete"
    local built=0 kept=0
    for i in "${ORDER[@]}"; do
        n=$((n + 1)); k=$((n - 1))
        part=${M_PART[i]} name=${M_NAME[i]} dir=${M_DIR[i]}
        [[ -f $dir/compile.sh ]] || continue
        mdir="$state/mod/${NEWID[k]}" bdir="$output/build/${NEWID[k]}"
        # --redo forces the requested modules (even without changes); every other module is
        # still built when its apps result is missing or stale. Before 29/11/2026 --redo skipped
        # those, so "--from patches --module X" (patches redoes every module) left out the
        # compile.sh outputs, e.g. the tethering APEX of system/BPF on kernel 4.19, and the
        # system booted to recovery,netbpfload-missing.
        if (( ${#REDO[@]} )) && [[ -n ${REDO[${NEWID[k]}]+x} ]]; then
            :
        elif [[ -f $mdir/apps && $(< "$mdir/apps") == "${NEWHASH[k]}" ]]; then
            kept=$((kept + 1)); continue
        fi
        info "- [apps] $part/$name"
        fetch_blobs "$i"   # BLOBS= (in place, or downloaded here and stored with their SHA-256)
        rm -rf -- "$bdir"; mkdir -p -- "$bdir/out"
        status=0
        ( cd -- "$dir" && HYOS_BUILD_DIR=$bdir HYOS_OUTPUT_DIR="$bdir/out" HYOS_PORT_DIR="$output/fs" \
            HYOS_PARTITION_DIR="$output/fs/$part" HYOS_MODULE_DIR=$dir HYOS_DEVICE=$device HYOS_EXTRACT_LINEAGE=${SRC_DIR[lineage]:-} HYOS_VENDOR_BASE=${BASE[vendor]:-} \
            HYOS_EXTRACT_HYPEROS=${SRC_DIR[hyperos]:-} HYOS_SIGN_APK="$SIGN_TOOL" bash "$dir/compile.sh" ) \
            > "$mdir/compile.log" 2>&1 < /dev/null || status=$?
        module_output "$mdir/compile.log" "compile.sh of $part/$name" "$status" || fail "compile.sh of \"$part/$name\" failed."
        if [[ ${M_SIGN[i]} == true ]]; then
            (cd -- "$bdir/out" && find . -mindepth 2 -type f \( -name '*.apk' -o -name '*.jar' \) -printf '%P\n') | sed 's|/|\t|' > "$bdir/apks.txt"
            sign_apks "$bdir/apks.txt" "$mdir/manifest" "$bdir/out"
        fi
        CUR_OPS="$mdir/ops-apps" CUR_TOUCHED="$mdir/touched"
        : > "$CUR_OPS"
        before=$(mktemp) after=$(mktemp)
        snapshot "$before"
        while IFS= read -r -d '' out; do
            rel=${out#"$bdir/out/"}
            [[ -n ${BASE[${rel%%/*}]+x} && $rel == */* ]] || fail "compile.sh of \"$part/$name\": output outside a port partition: $rel"
            mkdir -p -- "$(dirname -- "$output/fs/$rel")"
            cp -a --remove-destination -- "$out" "$output/fs/$rel"
            printf 'app %s\n' "$rel" >> "$mdir/manifest"
        done < <(find "$bdir/out" -mindepth 2 \( -type f -o -type l \) -print0 | LC_ALL=C sort -z)
        snapshot "$after"
        record_tree_changes "$before" "$after"
        rm -f -- "$before" "$after"
        LC_ALL=C sort -u -o "$CUR_TOUCHED" "$CUR_TOUCHED"
        printf '%s\n' "${NEWHASH[k]}" > "$mdir/apps"
        built=$((built + 1))
    done
    rm -f -- "$state/incomplete"
    info "Apps: $built built and installed, $kept kept."
    write_manifest
}

write_manifest() {
    local k manifest="$output/manifest.txt"
    : > "$manifest"
    for (( k = 0; k < ${#ORDER[@]}; k++ )); do
        [[ -f $state/mod/${NEWID[k]}/manifest ]] && cat -- "$state/mod/${NEWID[k]}/manifest" >> "$manifest"
    done
}

mkdir -p -- "$state/mod"
case $action in
    base) stage_base ;;
    patches) stage_patches ;;
    apps) stage_apps ;;
    build) stage_base; stage_patches; stage_apps ;;
esac
info "Port ($action) finished in $output"
printf '%s\n' "$output"
