#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# User decision (26/11/2026): init fatal routes reboot into recovery (the kernel also
# converts bootloader/fastboot requests to recovery). Keeps the reasons.
set -Eeuo pipefail
while IFS= read -r -d '' file; do
    grep -qE '^[[:space:]]*(reboot_on_failure[[:space:]]|critical([[:space:]]|$))' "$file" || continue
    tmp=$(mktemp "$HYOS_BUILD_DIR/failures.XXXXXX")
    awk '
    /^[[:space:]]*reboot_on_failure[[:space:]]+/ {
        target=$2
        n=split(target, parts, ",")
        reason=""
        for (i=2; i<=n; i++) {
            if (i==2 && (parts[i]=="bootloader" || parts[i]=="recovery" || parts[i]=="fastboot")) continue
            reason=reason "," parts[i]
        }
        sub(/reboot_on_failure[[:space:]]+[^[:space:]]+/, "reboot_on_failure reboot,recovery" reason)
    }
    /^[[:space:]]*critical([[:space:]]|$)/ {
        if ($0 ~ /(^|[[:space:]])target=/) sub(/target=[^[:space:]#]+/, "target=recovery")
        else sub(/critical/, "critical target=recovery")
    }
    { print }
    ' "$file" > "$tmp"
    # Keeps mode, owner and path; the port records the change and the metadata.
    cat "$tmp" > "$file"
    rm -f -- "$tmp"
done < <(find "$HYOS_PORT_DIR" -type f \( -name '*.rc' -o -name '*.[0-9]*rc' \) -print0)
