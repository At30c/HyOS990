#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990: battery drain report over ADB for a period of normal use or idle (for example a night).
# Read-only on the phone except the batterystats reset that marks the start.
#
# Usage: scripts/battery_report.sh start  [--serial SERIAL]
#        scripts/battery_report.sh report [--serial SERIAL] [--output DIR]
#   start   resets batterystats and saves the kernel counters (wakeup sources, suspend stats,
#           battery level and time) in out/battery-report/start/.
#   report  reads the same counters again and writes out/battery-report/<UTC time>/ with
#           summary.txt (drain per hour, time suspended, suspend count, the wakeup sources that held
#           the phone awake longest during the period, the most frequent wakeup reasons, the apps
#           with most CPU and wakelock time from batterystats) and raw/ with the full dumps.
#
# Root (KernelSU su) is needed for the kernel counters (/sys/kernel/debug/wakeup_sources,
# /sys/power/suspend_stats); without it only batterystats is used.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
source "$ROOT/scripts/dependencies.sh"
fail() { printf 'Error: %s\n' "$*" >&2; exit 2; }
info() { printf -- '- %s\n' "$*" >&2; }
usage='Usage: scripts/battery_report.sh start|report [--serial SERIAL] [--output DIR]'

action=${1:-}; shift || true
[[ $action == start || $action == report ]] || fail "$usage"
serial='' output=''
while [[ $# -gt 0 ]]; do
    case $1 in
        --serial) [[ $# -ge 2 ]] || fail "$usage"; serial=$2; shift 2 ;;
        --output) [[ $# -ge 2 ]] || fail "$usage"; output=$2; shift 2 ;;
        -h|--help) printf '%s\n' "$usage"; exit 0 ;;
        *) fail "$usage" ;;
    esac
done
hyos_check_dependencies device-check check-deps >/dev/null || fail 'Missing dependencies; run scripts/dependencies.sh check device-check.'

adb_args=()
[[ -n $serial ]] && adb_args=(-s "$serial")
[[ $(adb "${adb_args[@]}" get-state 2>/dev/null || true) == device ]] || fail 'No device in Android (adb get-state).'
root=0
[[ $(adb "${adb_args[@]}" shell 'su -c id' 2>/dev/null) == *uid=0* ]] && root=1
dev() {
    local shell=sh
    (( root )) && shell="su -c sh"
    printf '%s\n' "$1" | adb "${adb_args[@]}" shell "$shell" 2>&1 | tr -d '\r' || true
}

base="$HYOS_OUT_DIR/battery-report"
snapshot() { # DIR: kernel counters and battery state now
    mkdir -p -- "$1"
    date -u +%s > "$1/time"
    dev 'cat /sys/class/power_supply/battery/capacity' > "$1/capacity"
    dev 'cat /sys/class/power_supply/battery/status' > "$1/status"
    if (( root )); then
        dev 'cat /sys/kernel/debug/wakeup_sources' > "$1/wakeup_sources"
        dev 'for f in /sys/power/suspend_stats/*; do echo "${f##*/} $(cat $f)"; done' > "$1/suspend_stats"
        dev 'cat /sys/kernel/debug/suspend_time 2>/dev/null' > "$1/suspend_time"
    fi
}

if [[ $action == start ]]; then
    rm -rf -- "$base/start"
    snapshot "$base/start"
    dev 'dumpsys batterystats --reset' > /dev/null
    info "Start saved in $base/start (battery $(cat "$base/start/capacity")%, root=$root). Use the phone"
    info "normally or leave it idle, then run: scripts/battery_report.sh report"
    exit 0
fi

[[ -f $base/start/time ]] || fail 'No start snapshot: run scripts/battery_report.sh start first.'
[[ -n $output ]] || output="$base/$(date -u +%Y%m%dT%H%M%SZ)"
mkdir -p -- "$output/raw"
snapshot "$output/raw/end"
cp -r -- "$base/start" "$output/raw/start"
dev 'dumpsys batterystats' > "$output/raw/batterystats.txt"
dev 'dumpsys batterystats --checkin' > "$output/raw/batterystats-checkin.txt"
dev 'dumpsys alarm' > "$output/raw/alarm.txt"
dev 'dumpsys cpuinfo' > "$output/raw/cpuinfo.txt"
dev 'dumpsys deviceidle' > "$output/raw/deviceidle.txt"
(( root )) && dev 'dmesg' > "$output/raw/dmesg.txt"

s="$output/summary.txt"
t0=$(cat "$base/start/time"); t1=$(cat "$output/raw/end/time"); hours=$(awk -v a="$t0" -v b="$t1" 'BEGIN{printf "%.2f", (b-a)/3600}')
c0=$(cat "$base/start/capacity"); c1=$(cat "$output/raw/end/capacity")
{
    printf 'Period: %s h, battery %s%% -> %s%% (%s), %s%%/h\n' "$hours" "$c0" "$c1" "$(cat "$output/raw/end/status")" \
        "$(awk -v a="$c0" -v b="$c1" -v h="$hours" 'BEGIN{ if (h > 0) printf "%.2f", (a-b)/h; else print "?" }')"
    if (( root )); then
        printf '\nSuspend stats (end - start):\n'
        join <(sort "$base/start/suspend_stats") <(sort "$output/raw/end/suspend_stats") | \
            awk '$2 ~ /^[0-9]+$/ && $3 ~ /^[0-9]+$/ && $3 != $2 {printf "  %-24s %d\n", $1, $3 - $2}'
        printf '\nWakeup sources that kept the phone awake longest (active time, ms, end - start):\n'
        # columns: name active_count event_count wakeup_count expire_count active_since total_time max_time last_change prevent_suspend_time
        awk 'NR==FNR { if (FNR > 1) t[$1] = $7; next } FNR > 1 { d = $7 - (t[$1] + 0); if (d > 0) printf "%12d  %s (wakeups %s)\n", d, $1, $4 }' \
            "$base/start/wakeup_sources" "$output/raw/end/wakeup_sources" | sort -rn | head -15
        printf '\nMost frequent wakeup reasons in dmesg:\n'
        grep -oE 'Resume caused by [^\r]*|wakeup reason[^\r]*' "$output/raw/dmesg.txt" 2>/dev/null | sort | uniq -c | sort -rn | head -10 || true
    fi
    printf '\nTop wakelocks and CPU from batterystats (since the start reset):\n'
    grep -E '^\s+(Wake lock|Total cpu time|Foreground activities|Wakeup alarm)' "$output/raw/batterystats.txt" | \
        sed 's/^ \+/  /' | sort | uniq -c | sort -rn | head -10 || true
    grep -E '^  (Estimated power use|Uid [a-z0-9_]+: [0-9.]+)' "$output/raw/batterystats.txt" | head -15 || true
} > "$s"
cat "$s" >&2
info "Report in $output"
