#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Checks channels, exit code and reuse by catalog SHA.
set -Eeuo pipefail
ROOT=$(cd -- "${BASH_SOURCE[0]%/*}/.." && pwd)
mkdir -p "$ROOT/out/tests"
work=$(mktemp -d "$ROOT/out/tests/log-cache.XXXXXX")
trap 'rm -rf -- "$work"' EXIT
export HYOS_OUT_DIR="$work/out" HYOS_TOOLS_DIR="$work/tools"
source "$ROOT/scripts/dependencies.sh"
source "$ROOT/scripts/logging.sh"
cat > "$work/failure.sh" <<'SH'
printf 'answer\n'
printf 'compiler message\n' >&2
exit 7
SH
status=0
hyos_log_run "$work/failure.sh" kernel.sh > "$work/stdout" 2> "$work/stderr" || status=$?
[[ $status == 7 && $(< "$work/stdout") == answer ]]
grep -q 'compiler message' "$work/stderr"
logs=("$HYOS_OUT_DIR"/logs/kernel/*.log)
[[ ${#logs[@]} == 1 ]]
grep -q '^answer$' "${logs[0]}"
grep -q '^compiler message$' "${logs[0]}"
grep -q '^Exit code: 7$' "${logs[0]}"

mkdir -p "$work/root/scripts"
cp "$ROOT/scripts/dependencies.sh" "$work/root/scripts/dependencies.sh"
HYOS_ROOT="$work/root"
hyos_check_dependencies_full() { printf 'check\n' >> "$work/checks"; return 0; }
count_checks() { local -a lines; mapfile -t lines < "$work/checks"; [[ ${#lines[@]} == "$1" ]]; }
hyos_check_dependencies kernel build
hyos_check_dependencies kernel build
count_checks 1
printf '\n# Catalog modified by the test.\n' >> "$HYOS_ROOT/scripts/dependencies.sh"
hyos_check_dependencies kernel build
count_checks 2
hyos_check_dependencies repository build
hyos_check_dependencies package build
count_checks 2
HYOS_DEPS_FORCE=1 hyos_check_dependencies package check
count_checks 3
hyos_check_dependencies_full() { printf 'check\n' >> "$work/checks"; return 1; }
if HYOS_DEPS_FORCE=1 hyos_check_dependencies package check; then exit 1; fi
if hyos_check_dependencies kernel build; then exit 1; fi
count_checks 5
printf 'Logs and cache: tests passed.\n'
