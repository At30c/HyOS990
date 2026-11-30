#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: generic progress bar for long commands. Load with source.
#
# hyos_progress LABEL TOTAL MODE TARGET -- COMMAND...
#   MODE read : TARGET is the input file; measures the read position of the command
#               (and its subprocesses) in /proc/<pid>/fdinfo. Works for tar, lz4,
#               simg2img, lpunpack, md5sum etc., without needing support from the tool.
#   MODE write: TARGET is the output file; measures its size.
#   MODE dir  : TARGET is the output directory; measures the apparent size (du), every 2 s.
# On an interactive terminal, redraws a bar on stderr. Outside a terminal (logs),
# writes one line every 10%. HYOS_PROGRESS=0 disables the display.
# Returns the exit code of the command.

hyos_human_bytes() {
    local bytes=$1
    if (( bytes >= 1073741824 )); then
        printf '%d.%d GB' $((bytes / 1073741824)) $((bytes % 1073741824 * 10 / 1073741824))
    else
        printf '%d.%d MB' $((bytes / 1048576)) $((bytes % 1048576 * 10 / 1048576))
    fi
}

# Lists the process and all its descendants.
hyos_process_tree() {
    local pid child
    for pid in "$@"; do
        printf '%s\n' "$pid"
        for child in $(pgrep -P "$pid" 2>/dev/null); do hyos_process_tree "$child"; done
    done
}

# Highest read position of the TARGET file among the processes in the tree.
hyos_read_position() {
    local root=$1 target=$2 pid fd position best=-1 line
    for pid in $(hyos_process_tree "$root"); do
        for fd in /proc/"$pid"/fd/*; do
            [[ $(readlink -- "$fd" 2>/dev/null) == "$target" ]] || continue
            while read -r line; do
                if [[ $line == pos:* ]]; then
                    position=${line#pos:}
                    position=${position//[[:space:]]/}
                    (( position > best )) && best=$position
                    break
                fi
            done < "/proc/$pid/fdinfo/${fd##*/}" 2>/dev/null
        done
    done
    printf '%s' "$best"
}

hyos_progress_draw() {
    local label=$1 current=$2 total=$3 started=$4 percent filled bar speed elapsed
    (( total > 0 )) || total=1
    (( current > total )) && current=$total
    percent=$((current * 100 / total))
    elapsed=$((SECONDS - started))
    (( elapsed > 0 )) && speed=$((current / elapsed)) || speed=0
    if [[ -t 2 ]]; then
        filled=$((percent * 30 / 100))
        printf -v bar '%*s' "$filled" ''
        bar=${bar// /#}
        printf '\r  %s [%-30s] %3d%%  %s / %s  %s/s ' "$label" "$bar" "$percent" \
            "$(hyos_human_bytes "$current")" "$(hyos_human_bytes "$total")" "$(hyos_human_bytes "$speed")" >&2
    elif (( percent / 10 > HYOS_PROGRESS_STEP )); then
        HYOS_PROGRESS_STEP=$((percent / 10))
        printf '  %s: %d%% (%s / %s)\n' "$label" "$percent" \
            "$(hyos_human_bytes "$current")" "$(hyos_human_bytes "$total")" >&2
    fi
}

hyos_progress() {
    local label=$1 total=$2 mode=$3 target=$4 pid status current=0 value started=$SECONDS
    shift 4
    [[ ${1:-} == -- ]] && shift
    [[ $mode == read || $mode == write || $mode == dir ]] || { printf 'Error: invalid progress mode: %s\n' "$mode" >&2; return 2; }
    if [[ ${HYOS_PROGRESS:-1} == 0 ]]; then
        "$@"
        return
    fi
    [[ $mode != read ]] || target=$(readlink -f -- "$target")
    HYOS_PROGRESS_STEP=-1
    "$@" &
    pid=$!
    while kill -0 "$pid" 2>/dev/null; do
        if [[ $mode == read ]]; then
            value=$(hyos_read_position "$pid" "$target")
            (( value >= 0 )) && current=$value
        elif [[ $mode == write ]]; then
            value=$(stat -c %s -- "$target" 2>/dev/null || printf 0)
            current=$value
        else
            # du exits with an error on unreadable directories; what was summed still counts.
            value=$(du -sb --apparent-size -- "$target" 2>/dev/null | cut -f 1 || true)
            current=${value:-$current}
        fi
        hyos_progress_draw "$label" "$current" "$total" "$started"
        if [[ $mode == dir ]]; then sleep 2; else sleep 0.5; fi
    done
    status=0
    wait "$pid" || status=$?
    if (( status == 0 )); then
        hyos_progress_draw "$label" "$total" "$total" "$started"
    fi
    [[ ! -t 2 ]] || printf '\n' >&2
    return "$status"
}
