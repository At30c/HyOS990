#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# User decision (26/11/2026): init fatal routes reboot into recovery, through the kernel: they ask
# for "bootloader" (keeping the reasons) and the kernel decides (patch 0011: recovery; patch 0023,
# 02/12/2026: a normal restart when the ShitBootloader loader started the kernel, so the loader
# counts the failure and rolls back). A plain "recovery" stays for real requests (user, apps).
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
        sub(/reboot_on_failure[[:space:]]+[^[:space:]]+/, "reboot_on_failure reboot,bootloader" reason)
    }
    /^[[:space:]]*critical([[:space:]]|$)/ {
        if ($0 ~ /(^|[[:space:]])target=/) sub(/target=[^[:space:]#]+/, "target=bootloader")
        else sub(/critical/, "critical target=bootloader")
    }
    { print }
    ' "$file" > "$tmp"
    # Keeps mode, owner and path; the port records the change and the metadata.
    cat "$tmp" > "$file"
    rm -f -- "$tmp"
done < <(find "$HYOS_PORT_DIR" -type f \( -name '*.rc' -o -name '*.[0-9]*rc' \) -print0)
