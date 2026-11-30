#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -Eeuo pipefail

vintf="$HYOS_PARTITION_DIR/system/etc/vintf"
[[ -d $vintf ]] || { printf 'Error: System VINTF missing.\n' >&2; exit 1; }

while IFS= read -r -d '' xml; do
    temporary="$HYOS_BUILD_DIR/vintf.xml"
    perl -0777 -pe '
        s{(^[ \t]*<hal\b[^>]*>.*?^[ \t]*</hal>[ \t]*\r?\n?)}{
            my $block = $1;
            $block =~ m{<name>\s*vendor\.(?:qti|qualcomm)\.[^<]+</name>}
                ? "" : $block;
        }gmse;
        die "Qualcomm declaration in an unexpected format in $ARGV\n"
            if m{<name>\s*vendor\.(?:qti|qualcomm)\.};
    ' "$xml" > "$temporary"
    if ! cmp -s -- "$xml" "$temporary"; then
        cat "$temporary" > "$xml"
        printf 'Qualcomm HALs removed from %s\n' "${xml#"$vintf"/}"
    fi
done < <(find "$vintf" -type f -name '*.xml' -print0)
