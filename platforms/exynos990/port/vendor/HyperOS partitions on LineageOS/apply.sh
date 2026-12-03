#!/usr/bin/env bash
# LineageOS 24.0 vendor base (docs/lineage-base.md): its fstab (VENDOR_FSTAB, fstab.exynos990) already has system,
# system_ext and product in ext4 and erofs and vendor in erofs. HyperOS also needs, as in the
# Samsung base module "EROFS fstab and HyperOS partitions":
#  - odm (erofs; scripts/lineage_vendor.sh extracts the vendor/odm of LineageOS as its own
#    partition, where HyperOS keeps the ODM identification props), mi_ext (/mnt/vendor/mi_ext, erofs), system_dlkm (ext4) and vendor_dlkm (erofs), after the
#    last product entry, first stage, nofail;
#  - the mi_ext overlays from the nezha fstab.qcom (same filter: no /product/pangu layers).
# No avb flags, like the LineageOS entries (the vbmeta is disabled, flags=3).
# By At30c, GPL-3.0-or-later.
set -Eeuo pipefail
f="$HYOS_PARTITION_DIR/etc/${HYOS_PLAT_VENDOR_FSTAB:?VENDOR_FSTAB missing from platform.conf}"
[[ -f $f ]] || { echo "Error: $f not found" >&2; exit 1; }
grep -qE '^mi_ext[[:space:]]' "$f" && { echo "Error: $f already has mi_ext (applied twice?)" >&2; exit 1; }
for p in /system /system_ext /vendor /product; do
    grep -qP "^\S+\s+\Q$p\E\s+erofs\s" "$f" || { echo "Error: LineageOS fstab without an erofs $p entry" >&2; exit 1; }
done
tmp=$(mktemp)
last=$(awk '$2 == "/product" { n = NR } END { print n + 0 }' "$f")
(( last > 0 )) || { echo 'Error: no /product entry in the LineageOS fstab' >&2; exit 1; }
awk -v OFS='\t' -v last="$last" '
    { print }
    NR == last {
        print "odm", "/odm", "erofs", "ro", "wait,logical,first_stage_mount"
        print "mi_ext", "/mnt/vendor/mi_ext", "erofs", "ro", "wait,logical,first_stage_mount,nofail"
        print "system_dlkm", "/system_dlkm", "ext4", "ro", "wait,logical,first_stage_mount,nofail"
        print "vendor_dlkm", "/vendor_dlkm", "erofs", "ro", "wait,logical,first_stage_mount,nofail"
    }' "$f" > "$tmp"
source_file="$HYOS_EXTRACT_HYPEROS/fs/vendor/etc/fstab.qcom"
[[ -f $source_file ]] || { echo "Error: donor fstab missing: $source_file" >&2; rm -f "$tmp"; exit 1; }
awk -v OFS='\t' '
    $1 == "overlay" && $3 == "overlay" {
        o = $4
        gsub(/\/product\/pangu\/system\/[^:,]*:/, "", o)
        if (o !~ /lowerdir=\/mnt\/vendor\/mi_ext\//) next
        print $1, $2, $3, o, $5; n++
    }
    $1 == "/mnt/vendor/mi_ext" && $2 == "/mi_ext" && $3 == "erofs" { print $1, $2, $3, $4, $5; b++ }
    END { if (n < 20 || b != 1) { printf "Error: unexpected mi_ext overlays (%d, bind %d)\n", n, b > "/dev/stderr"; exit 1 } }
' "$source_file" >> "$tmp" || { rm -f "$tmp"; exit 1; }
grep -qP '^overlay\t/product/etc/permissions\toverlay\t' "$tmp" || \
    { echo "Error: product/etc/permissions overlay not generated" >&2; rm -f "$tmp"; exit 1; }
cat "$tmp" > "$f"
rm -f "$tmp"
echo 'HyperOS partitions and mi_ext overlays added to the LineageOS fstab.'
