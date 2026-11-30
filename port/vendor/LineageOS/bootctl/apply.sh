#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the AOSP default boot control HAL built by scripts/bootctl_build.sh from the LineageOS
# trees (AIDL android.hardware.boot V1). It runs in hal_bootctl_default, a domain the Samsung
# policy already has, with misc access. Used by virtual A/B (vendor/Virtual A-B).
set -Eeuo pipefail
root=$(cd -- "$HYOS_MODULE_DIR/../../.." && pwd)
source "$root/scripts/dependencies.sh"
vendor=$HYOS_PARTITION_DIR
# Linked against the vendor of the base: the LineageOS base gets its own result.
suffix=-lineage
output=${HYOS_BOOTCTL_OUTPUT_DIR:-"$HYOS_OUT_DIR/bootctl/$HYOS_DEVICE$suffix"}
result="$output/current"
# A patch added after the last build is not in BUILD-INPUTS; any unlisted one forces a rebuild.
unlisted_patch() {
    local patch_file
    for patch_file in "$root"/patches/bootctl/*.patch; do
        [[ -f $patch_file ]] || continue
        grep -Fq -- "$patch_file" "$result/BUILD-INPUTS.sha256" || return 0
    done
    return 1
}
if [[ ! -f $result/BUILD-INPUTS.sha256 ]] || ! sha256sum --status -c "$result/BUILD-INPUTS.sha256" || unlisted_patch; then
    bash "$root/scripts/bootctl_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
(cd "$result" && sha256sum --status -c SHA256SUMS) || {
    echo 'Error: boot control result diverges from its SHA256SUMS.' >&2; exit 1;
}
for xml in "$vendor/etc/vintf/manifest.xml" "$vendor/etc/vintf/manifest/"*.xml; do
    [[ -f $xml && ${xml##*/} != android.hardware.boot-service.default.xml ]] || continue
    if grep -Fq '<name>android.hardware.boot</name>' "$xml"; then
        echo "Error: another boot control HAL declared in $xml." >&2; exit 1
    fi
done
grep -Fq '(typeattributeset hal_bootctl_server (hal_bootctl_default))' "$vendor/etc/selinux/vendor_sepolicy.cil" || {
    echo 'Error: hal_bootctl_default domain missing from the vendor policy.' >&2; exit 1;
}
install -D -m 0755 -- "$result/vendor/bin/hw/android.hardware.boot-service.default" \
    "$vendor/bin/hw/android.hardware.boot-service.default"
install -D -m 0644 -- "$result/vendor/etc/init/android.hardware.boot-service.default.rc" \
    "$vendor/etc/init/android.hardware.boot-service.default.rc"
install -D -m 0644 -- "$result/vendor/etc/vintf/manifest/android.hardware.boot-service.default.xml" \
    "$vendor/etc/vintf/manifest/android.hardware.boot-service.default.xml"
mkdir -p "$vendor/etc/aosp-bootctl"
cp -- "$result/ORIGIN.txt" "$result/NOTICE" "$result/SHA256SUMS" "$vendor/etc/aosp-bootctl/"
fc="$vendor/etc/selinux/vendor_file_contexts"
line='/(vendor|system/vendor)/bin/hw/android\.hardware\.boot-service\.default u:object_r:hal_bootctl_default_exec:s0'
grep -Fqx -- "$line" "$fc" || printf '%s\n' "$line" >> "$fc"
# SELinux: the Samsung hal_bootctl_default (Android 11 policy) cannot read the properties the
# Android 17 platform labels for ro.boot.slot_suffix (exported_default_prop) and the fstab lookup
# (default_prop, persist_debug_prop); without them libboot_control Init fails and the HAL aborts,
# leaving vold waiting for IBootControl/default and /data unmounted (third A/B test, 24/11/2026).
cil="$vendor/etc/selinux/vendor_sepolicy.cil"
pub="$vendor/etc/selinux/plat_pub_versioned.cil"
# Only the Samsung Android 11 policy (30.0) lacks them; the LineageOS 24.0 (202604) AOSP domain has them.
if [[ $(cat "$vendor/etc/selinux/plat_sepolicy_vers.txt" 2>/dev/null) == 30.0 ]] && ! grep -q 'HYOS990-BOOTCTL' "$cil"; then
    for t in default_prop_30_0 exported_default_prop_30_0 persist_debug_prop_30_0 gsi_metadata_file_30_0 kmsg_device_30_0; do
        grep -q "[( ]$t[) ]" "$pub" || { echo "Error: platform type missing: $t" >&2; exit 1; }
    done
    cat >> "$cil" <<'CIL'
; HYOS990-BOOTCTL: properties and paths the AOSP boot control HAL reads on Android 17.
(allow hal_bootctl_default default_prop_30_0 (file (read getattr map open)))
(allow hal_bootctl_default exported_default_prop_30_0 (file (read getattr map open)))
(allow hal_bootctl_default persist_debug_prop_30_0 (file (read getattr map open)))
(allow hal_bootctl_default gsi_metadata_file_30_0 (dir (search)))
(allow hal_bootctl_default kmsg_device_30_0 (chr_file (write open getattr)))
CIL
fi
echo 'Boot control HAL installed.'
