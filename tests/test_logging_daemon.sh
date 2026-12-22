#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_log_run must return when the wrapped script ends even if it left a daemon running that closed
# its stdio (the adb server started by scripts/wsl_check.sh kept the tee pipes open and build.sh
# waited forever after "Build finished.", 22/12/2026).
set -Eeuo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
work=$(mktemp -d)
trap 'pkill -f "sleep 31" 2>/dev/null || true; rm -rf -- "$work"' EXIT
cat > "$work/child.sh" <<'S'
echo child-start
bash -c 'exec >/dev/null 2>&1 </dev/null; sleep 31' &
echo child-end
S
source "$root/scripts/logging.sh"
start=$(date +%s)
HYOS_OUT_DIR=$work hyos_log_run "$work/child.sh" daemon-test > /dev/null 2>&1
elapsed=$(( $(date +%s) - start ))
(( elapsed < 10 )) || { echo "FAIL: hyos_log_run waited ${elapsed} s for the daemon" >&2; exit 1; }
log=$(echo "$work"/logs/daemon-test/*.log)
grep -qx child-end "$log" && grep -qx 'Exit code: 0' "$log" || { echo "FAIL: incomplete log" >&2; cat "$log" >&2; exit 1; }
echo 'test_logging_daemon: OK'
