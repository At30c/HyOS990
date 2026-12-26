#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Every file a port module installs under bin/ or xbin/ must be executable in Git (mode 100755): on a
# fresh checkout (GitHub Actions) the port copies the files with their Git mode, so a 100644 script is
# installed as 0644. The kernel slot postinstall lost its mode on 25/12/2026, and the 0.4.4 OTA built
# on Actions came out without its postinstall (scripts/ota_payload.sh now refuses that case too).
set -Eeuo pipefail
ROOT=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
cd "$ROOT"
git rev-parse --is-inside-work-tree > /dev/null 2>&1 || { echo "test_exec_modes: skipped (not a Git checkout)"; exit 0; }
list=$(git ls-files -s -- 'port/*/files/*' 'platforms/*/port/*/files/*' 'devices/*/port/*/files/*' |
    awk -F'\t' '$2 ~ /\/x?bin\/[^\/]+$/ { split($1, m, " "); print m[1] "\t" $2 }')
total=$(printf '%s\n' "$list" | grep -c . || true)
(( total > 0 )) || { echo "FAILED: no module file under bin/ found (pathspec changed?)" >&2; exit 1; }
bad=$(printf '%s\n' "$list" | awk -F'\t' '$1 != "100755" && $1 != "120000"')
if [[ -n $bad ]]; then
    echo "FAILED: module files under bin/ or xbin/ without the executable mode in Git:" >&2
    printf '%s\n' "$bad" | sed 's/^/  /' >&2
    exit 1
fi
echo "test_exec_modes: OK ($total files under bin/ or xbin/)"
