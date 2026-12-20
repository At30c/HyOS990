#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the HyOS990 fingerprint HAL built by scripts/fingerprint_hal_build.sh
# (modules/exynos990/fingerprint, 02/12/2026) over the LineageOS one with the same name: the
# LineageOS Samsung AIDL HAL plus the HyperOS finger events (VENDOR 22/23), the Xiaomi
# IXiaomiFingerprint extension and the sec_ts reader mode, so HyperOS needs no fingerprint code in
# services.jar. Runs in the LineageOS hal_fingerprint_default domain.
set -Eeuo pipefail
root=${HYOS_ROOT_DIR:?}
source "$root/scripts/dependencies.sh"
vendor=$HYOS_PARTITION_DIR
output=${HYOS_FPHAL_OUTPUT_DIR:-"$HYOS_OUT_DIR/fingerprint-hal/$HYOS_DEVICE-lineage"}
result="$output/current"
if [[ ! -f $result/BUILD-INPUTS.sha256 ]] || ! sha256sum --status -c "$result/BUILD-INPUTS.sha256" 2>/dev/null ||
   [[ $(find "$root/modules/exynos990/fingerprint" -type f | wc -l) != $(grep -c "/modules/exynos990/fingerprint/" "$result/BUILD-INPUTS.sha256") ]]; then
    bash "$root/scripts/fingerprint_hal_build.sh" "$HYOS_DEVICE" --port-dir "${HYOS_PORT_DIR%/fs}" --output "$output"
fi
(cd "$result" && sha256sum --status -c SHA256SUMS) || { echo 'Error: fingerprint HAL result diverges from its SHA256SUMS.' >&2; exit 1; }
bin=bin/hw/android.hardware.biometrics.fingerprint-service.samsung
[[ -f $vendor/$bin ]] || { echo "Error: the vendor has no $bin to replace." >&2; exit 1; }
install -m 0755 -- "$result/vendor/$bin" "$vendor/$bin"
install -m 0644 -- "$result/vendor/etc/init/android.hardware.biometrics.fingerprint-service.samsung.rc" \
    "$vendor/etc/init/android.hardware.biometrics.fingerprint-service.samsung.rc"
install -m 0644 -- "$result/vendor/etc/vintf/manifest/android.hardware.biometrics.fingerprint-service.samsung.xml" \
    "$vendor/etc/vintf/manifest/android.hardware.biometrics.fingerprint-service.samsung.xml"
mkdir -p "$vendor/etc/hyos-fingerprint"
cp -- "$result/ORIGIN.txt" "$result/NOTICE" "$result/SHA256SUMS" "$vendor/etc/hyos-fingerprint/"
sel="$vendor/etc/selinux"
cil=$sel/vendor_sepolicy.cil sc=$sel/vendor_service_contexts
grep -q 'HYOS990-FPHAL' "$cil" && { echo 'Error: fingerprint HAL rules already present.' >&2; exit 1; }
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in system_server system_app; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || { echo "Error: platform type missing: ${t}_$v" >&2; exit 1; }
done
for t in hal_fingerprint_default sysfs_sec_touchscreen sysfs_touchscreen_writable; do
    grep -Eq "\(type $t\)" "$cil" || { echo "Error: vendor type missing: $t" >&2; exit 1; }
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-FPHAL-BEGIN (vendor/LineageOS fingerprint/): Xiaomi extension and sec_ts reader mode
(type hyos_fingerprint_ext_service)
(roletype object_r hyos_fingerprint_ext_service)
(typeattributeset service_manager_type (hyos_fingerprint_ext_service))
(allow hal_fingerprint_default hyos_fingerprint_ext_service (service_manager (add find)))
(allow system_server_@V@ hyos_fingerprint_ext_service (service_manager (find)))
(allow system_app_@V@ hyos_fingerprint_ext_service (service_manager (find)))
(allow system_app_@V@ hal_fingerprint_default (binder (call transfer)))
(allow hal_fingerprint_default system_app_@V@ (binder (call transfer)))
(allow hal_fingerprint_default sysfs_sec_touchscreen (dir (search)))
(allow hal_fingerprint_default sysfs_sec_touchscreen (file (read getattr open)))
(allow hal_fingerprint_default sysfs_touchscreen_writable (file (write getattr open append)))
; HYOS990-FPHAL-END
CIL
grep -q '^vendor\.xiaomi\.hardware\.fingerprintextension\.IXiaomiFingerprint/default ' "$sc" &&
    { echo 'Error: IXiaomiFingerprint service context already present.' >&2; exit 1; }
printf 'vendor.xiaomi.hardware.fingerprintextension.IXiaomiFingerprint/default u:object_r:hyos_fingerprint_ext_service:s0\n' >> "$sc"
echo 'HyOS990 fingerprint HAL installed.'
