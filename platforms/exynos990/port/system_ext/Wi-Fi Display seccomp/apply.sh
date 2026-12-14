#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Appends to system_ext/etc/seccomp_policy/wfdservice64.policy every call of syscalls.txt it does
# not name yet. The list is what the HyOS990 test kit needed for a whole cast (session, capture,
# RTSP, audio), 13/12/2026.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
policy="$HYOS_PARTITION_DIR/etc/seccomp_policy/wfdservice64.policy"
[[ -f $policy ]] || fail 'wfdservice64.policy missing (HyperOS wfdservice64 not in system_ext?)'
grep -q 'HyOS990' "$policy" && fail 'already completed (applied twice?)'
added=()
while read -r call; do
    [[ -z $call || $call == \#* ]] && continue
    grep -qE "^$call:" "$policy" || added+=("$call")
done < "$HYOS_MODULE_DIR/syscalls.txt"
(( ${#added[@]} )) || fail 'nothing to add: the policy already names every call.'
{
    printf '\n# HyOS990: arm64 calls of the Android 17 libc, libutils and libgui (the list above names\n'
    printf '# 32-bit-only fstatat and misses them; the process got SIGSYS on newfstatat).\n'
    printf '%s: 1\n' "${added[@]}"
} >> "$policy"
printf -- '- wfdservice64 seccomp: %d calls added\n' "${#added[@]}" >&2
