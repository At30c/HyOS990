#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_displayfeature SELinux domain for the IDisplayFeature HAL (LineageOS 24.0 vendor policy):
# - transition from init; binder through servicemanager, with its own service type for the
#   instance (vendor_service_contexts) that the service adds;
# - clients: system_server (DisplayFeatureManagerService; 27/11/2026: "denied { find } ...
#   displayfeature_aidl.IDisplayFeature/default ... default_android_service") and
#   surfaceflinger (MiSurfaceFlinger); callbacks go back over binder;
# - the mDNIe nodes (/sys/class/mdnie/mdnie, labeled sysfs_lcd_writable by the Exynos 990 LineageOS
#   vendor for its LiveDisplay HAL, sysfs_mdnie_writable by the Exynos 9611 one);
# - writing to logd. Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
[[ -f $cil && -f $fc && -f $sc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-DISPLAYFEATURE' "$cil" && fail 'hyos_displayfeature rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init binder_device servicemanager system_server surfaceflinger sysfs logdw_socket logd; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
# mDNIe label: sysfs_lcd_writable through vendor_file_contexts on the Exynos 990 vendor, sysfs_mdnie_writable through
# a genfscon (/devices/platform/panel/panel_drv/lcd/panel/mdnie/) on the Exynos 9611 one.
if grep -Eq '\(type sysfs_lcd_writable\)' "$cil" && grep -q 'panel/mdnie' "$fc"; then
    mdnie=sysfs_lcd_writable
elif grep -Eq '\(type sysfs_mdnie_writable\)' "$cil" && grep -Eq '^\(genfscon sysfs "[^"]*/mdnie/?" \(u object_r sysfs_mdnie_writable ' "$cil"; then
    mdnie=sysfs_mdnie_writable
else
    fail 'mDNIe sysfs label missing (sysfs_lcd_writable in vendor_file_contexts or a sysfs_mdnie_writable genfscon).'
fi
sed "s/@V@/$v/g; s/@MDNIE@/$mdnie/g" >> "$cil" <<'CIL'
; HYOS990-DISPLAYFEATURE-BEGIN (port/vendor/Xiaomi display feature HAL)
(type hyos_displayfeature)
(roletype object_r hyos_displayfeature)
(type hyos_displayfeature_exec)
(roletype object_r hyos_displayfeature_exec)
(type hyos_displayfeature_service)
(roletype object_r hyos_displayfeature_service)
(typeattributeset domain (hyos_displayfeature))
(typeattributeset file_type (hyos_displayfeature_exec))
(typeattributeset exec_type (hyos_displayfeature_exec))
(typeattributeset vendor_file_type (hyos_displayfeature_exec))
(typeattributeset service_manager_type (hyos_displayfeature_service))
(allow init_@V@ hyos_displayfeature_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_displayfeature (process (transition)))
(allow init_@V@ hyos_displayfeature (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_displayfeature (process (noatsecure)))
(allow hyos_displayfeature hyos_displayfeature_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_displayfeature_exec process hyos_displayfeature)
(allow hyos_displayfeature binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_displayfeature servicemanager_@V@ (binder (call transfer)))
(allow hyos_displayfeature servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_displayfeature (binder (call transfer)))
(allow servicemanager_@V@ hyos_displayfeature (dir (search)))
(allow servicemanager_@V@ hyos_displayfeature (file (read open getattr)))
(allow servicemanager_@V@ hyos_displayfeature (process (getattr)))
(allow hyos_displayfeature hyos_displayfeature_service (service_manager (add find)))
(allow system_server_@V@ hyos_displayfeature_service (service_manager (find)))
(allow surfaceflinger_@V@ hyos_displayfeature_service (service_manager (find)))
(allow system_server_@V@ hyos_displayfeature (binder (call transfer)))
(allow surfaceflinger_@V@ hyos_displayfeature (binder (call transfer)))
(allow hyos_displayfeature system_server_@V@ (binder (call transfer)))
(allow hyos_displayfeature surfaceflinger_@V@ (binder (call transfer)))
(allow hyos_displayfeature sysfs_@V@ (dir (search)))
(allow hyos_displayfeature sysfs_@V@ (lnk_file (read getattr)))
(allow hyos_displayfeature @MDNIE@ (dir (search)))
(allow hyos_displayfeature @MDNIE@ (file (read write open getattr)))
(allow hyos_displayfeature logdw_socket_@V@ (sock_file (write)))
(allow hyos_displayfeature logd_@V@ (unix_dgram_socket (sendto)))
; HYOS990-DISPLAYFEATURE-END
CIL
grep -q '^vendor\.xiaomi\.hardware\.displayfeature_aidl\.IDisplayFeature/default ' "$sc" && fail 'IDisplayFeature service context already present.'
printf 'vendor.xiaomi.hardware.displayfeature_aidl.IDisplayFeature/default u:object_r:hyos_displayfeature_service:s0\n' >> "$sc"
