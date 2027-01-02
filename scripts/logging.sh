#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Log of each run, keeping stdout and stderr separately.
hyos_log_run() {
    local entry=$1 label=$2; shift 2
    label=${label%.sh}
    local root=${HYOS_OUT_DIR:-"${HYOS_ROOT:-${ROOT:-.}}/out"}
    local file out_fd err_fd out_pid err_pid status out_status err_status arg announce=1
    mkdir -p -- "$root/logs/$label" || return 1
    file=$(mktemp "$root/logs/$label/$(date -u +%Y%m%dT%H%M%SZ).XXXXXX.log") || return 1
    for arg in "$@"; do [[ $arg != check-deps ]] || announce=0; done
    if [[ $announce == 1 && ( -z ${HYOS_RUN_LOG:-} || $label == kernel || $label == build || $label == audio_build ) ]]; then
        printf 'Log: %s\n' "$file" >&2
    fi
    printf 'Start UTC: %s\nScript: %s\n' "$(date -u +%FT%TZ)" "$entry" >> "$file"
    # The tee fds are closed in the child (after the dup to 1 and 2): a daemon it starts (the adb
    # server of scripts/wsl_check.sh, 22/12/2026) would otherwise keep them open, and the waits below
    # never end.
    exec {out_fd}> >(tee -a "$file")
    out_pid=$!
    exec {err_fd}> >(tee -a "$file" >&2)
    err_pid=$!
    # HYOS_TOP_LOG: the log of the outermost run (build.sh), for output that skips the terminal (the
    # module scripts of scripts/port.sh, 02/01/2027).
    if HYOS_LOG_WRAPPED="$entry" HYOS_RUN_LOG="$file" HYOS_TOP_LOG="${HYOS_TOP_LOG:-$file}" bash "$entry" "$@" >&$out_fd 2>&$err_fd {out_fd}>&- {err_fd}>&-; then
        status=0
    else
        status=$?
    fi
    exec {out_fd}>&-
    exec {err_fd}>&-
    out_status=0; err_status=0
    wait "$out_pid" || out_status=$?
    wait "$err_pid" || err_status=$?
    if (( status == 0 && (out_status != 0 || err_status != 0) )); then status=1; fi
    printf '\nEnd UTC: %s\nExit code: %d\n' "$(date -u +%FT%TZ)" "$status" >> "$file"
    return "$status"
}
