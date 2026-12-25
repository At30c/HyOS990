#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the HyOS990 vibrator HAL built by scripts/vibrator_build.sh (modules/exynos990/vibrator,
# 02/12/2026) over the LineageOS one with the same name: every AOSP effect, the HyperOS effect ids
# and composition through the cs40l2x playback queue, with the effect table in
# /vendor/etc/hyos_haptics.conf, and the Xiaomi IVibratorExt as its binder extension (also registered as
# IVibrator/vibratorfeature, 25/12/2026). Runs in hal_vibrator_default; the queue, duration and wave count
# nodes get the sysfs_vibrator label the LineageOS policy gives to the other vibrator nodes.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
vendor=$HYOS_PARTITION_DIR
output=${HYOS_VIBRATOR_OUTPUT_DIR:-"$HYOS_OUT_DIR/vibrator/$HYOS_DEVICE-lineage"}
result="$output/current"
if [[ ! -f $result/BUILD-INPUTS.sha256 ]] || ! sha256sum --status -c "$result/BUILD-INPUTS.sha256" 2>/dev/null ||
   [[ $(find "$root/modules/exynos990/vibrator" -type f | wc -l) != $(grep -c "/modules/exynos990/vibrator/" "$result/BUILD-INPUTS.sha256") ]]; then
    bash "$root/scripts/vibrator_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
(cd "$result" && sha256sum --status -c SHA256SUMS) || { echo 'Error: vibrator HAL result diverges from its SHA256SUMS.' >&2; exit 1; }
bin=bin/hw/android.hardware.vibrator-service.samsung
[[ -f $vendor/$bin ]] || { echo "Error: the vendor has no $bin to replace." >&2; exit 1; }
install -m 0755 -- "$result/vendor/$bin" "$vendor/$bin"
install -m 0644 -- "$result/vendor/etc/init/android.hardware.vibrator-service.samsung.rc" \
    "$vendor/etc/init/android.hardware.vibrator-service.samsung.rc"
install -m 0644 -- "$result/vendor/etc/vintf/manifest/android.hardware.vibrator-service.samsung.xml" \
    "$vendor/etc/vintf/manifest/android.hardware.vibrator-service.samsung.xml"
install -m 0644 -- "$result/vendor/etc/hyos_haptics.conf" "$vendor/etc/hyos_haptics.conf"
mkdir -p "$vendor/etc/hyos-vibrator"
cp -- "$result/ORIGIN.txt" "$result/NOTICE" "$result/SHA256SUMS" "$vendor/etc/hyos-vibrator/"
cil="$vendor/etc/selinux/vendor_sepolicy.cil"
grep -q 'HYOS990-VIBRATOR' "$cil" && { echo 'Error: vibrator HAL rules already present.' >&2; exit 1; }
grep -q '"/devices/virtual/timed_output/vibrator/cp_trigger_index" (u object_r sysfs_vibrator' "$cil" ||
    { echo 'Error: the vendor policy does not label the cs40l2x nodes sysfs_vibrator.' >&2; exit 1; }
{
    echo '; HYOS990-VIBRATOR (vendor/LineageOS vibrator/): cs40l2x nodes the HyOS990 vibrator HAL uses'
    for node in cp_trigger_queue cp_trigger_duration num_waves; do
        grep -q "\"/devices/virtual/timed_output/vibrator/$node\"" "$cil" && continue
        printf '(genfscon sysfs "/devices/virtual/timed_output/vibrator/%s" (u object_r sysfs_vibrator ((s0) (s0))))\n' "$node"
    done
} >> "$cil"
# IVibrator/vibratorfeature (the same binder, for the HyperOS IVibratorExt): labeled like the default
# instance so that hal_vibrator_default may add it and system_server find it (it was
# default_android_service and denied before, 25/12/2026).
sc="$vendor/etc/selinux/vendor_service_contexts"
[[ -f $sc ]] || { echo 'Error: vendor_service_contexts missing.' >&2; exit 1; }
grep -q '^android\.hardware\.vibrator\.IVibrator/vibratorfeature[[:space:]]' "$sc" ||
    printf 'android.hardware.vibrator.IVibrator/vibratorfeature u:object_r:hal_vibrator_service:s0\n' >> "$sc"
echo 'HyOS990 vibrator HAL installed.'
