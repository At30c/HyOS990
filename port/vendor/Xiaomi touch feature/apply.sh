#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_touchfeature SELinux domain for the ITouchFeature HAL (LineageOS 24.0 vendor policy):
# - transition from init; binder through servicemanager, with its own service type for the
#   instance (vendor_service_contexts) that the service adds;
# - clients of miui.util.ITouchFeature (system_server and the system/platform/priv apps): find
#   and binder calls both ways (registerCallback passes a binder);
# - the sec_ts nodes, with the same access as the LineageOS touch HAL (hal_lineage_touch_default):
#   read sysfs_sec_touchscreen, read/write sysfs_touchscreen_writable (cmd);
# - writing to logd. Platform types carry the vendor policy version.
# - reading vendor_default_prop: ro.vendor.hyos.touch_width (props.txt), the panel width that scales the
#   HyperOS edge suppression to set_grip_data (29/12/2026).
# - system_server: the same sec_ts access, for the HyosTouchPower (double tap) and HyosFodTouch
#   bridges of services.jar (27/11/2026: "denied { write } ... sysfs_touchscreen_writable").
# - vendor_touchfeature_prop, the nezha type of ro.vendor.touchfeature.type and the other touch feature
#   properties (contexts from nezha's vendor_property_contexts, readers as in its vendor policy, limited to
#   the domains of this policy). As vendor_default_prop, Settings (system_app) and system_server were denied
#   ro.vendor.touchfeature.type and read 0: no edge option, and the framework edge suppression stayed off
#   (owner's report on 0.4.5, 29/12/2026).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts pc=$sel/vendor_property_contexts
[[ -f $cil && -f $fc && -f $sc && -f $pc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-TOUCHFEATURE' "$cil" && fail 'hyos_touchfeature rules already present (applied twice?)'
grep -Eq '\(type vendor_touchfeature_prop\)' "$cil" && fail 'vendor_touchfeature_prop already declared in the vendor.'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init binder_device servicemanager system_server system_app platform_app priv_app sysfs logdw_socket logd vendor_default_prop \
         vendor_init surfaceflinger shell; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for t in sysfs_sec_touchscreen sysfs_touchscreen_writable; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-TOUCHFEATURE-BEGIN (port/vendor/Xiaomi touch feature)
(type hyos_touchfeature)
(roletype object_r hyos_touchfeature)
(type hyos_touchfeature_exec)
(roletype object_r hyos_touchfeature_exec)
(type hyos_touchfeature_service)
(roletype object_r hyos_touchfeature_service)
(typeattributeset domain (hyos_touchfeature))
(typeattributeset file_type (hyos_touchfeature_exec))
(typeattributeset exec_type (hyos_touchfeature_exec))
(typeattributeset vendor_file_type (hyos_touchfeature_exec))
(typeattributeset service_manager_type (hyos_touchfeature_service))
(allow init_@V@ hyos_touchfeature_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_touchfeature (process (transition)))
(allow init_@V@ hyos_touchfeature (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_touchfeature (process (noatsecure)))
(allow hyos_touchfeature hyos_touchfeature_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_touchfeature_exec process hyos_touchfeature)
(allow hyos_touchfeature binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_touchfeature servicemanager_@V@ (binder (call transfer)))
(allow hyos_touchfeature servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_touchfeature (binder (call transfer)))
(allow servicemanager_@V@ hyos_touchfeature (dir (search)))
(allow servicemanager_@V@ hyos_touchfeature (file (read open getattr)))
(allow servicemanager_@V@ hyos_touchfeature (process (getattr)))
(allow hyos_touchfeature hyos_touchfeature_service (service_manager (add find)))
(allow system_server_@V@ hyos_touchfeature_service (service_manager (find)))
(allow system_app_@V@ hyos_touchfeature_service (service_manager (find)))
(allow platform_app_@V@ hyos_touchfeature_service (service_manager (find)))
(allow priv_app_@V@ hyos_touchfeature_service (service_manager (find)))
(allow system_server_@V@ hyos_touchfeature (binder (call transfer)))
(allow system_app_@V@ hyos_touchfeature (binder (call transfer)))
(allow platform_app_@V@ hyos_touchfeature (binder (call transfer)))
(allow priv_app_@V@ hyos_touchfeature (binder (call transfer)))
(allow hyos_touchfeature system_server_@V@ (binder (call transfer)))
(allow hyos_touchfeature system_app_@V@ (binder (call transfer)))
(allow hyos_touchfeature platform_app_@V@ (binder (call transfer)))
(allow hyos_touchfeature priv_app_@V@ (binder (call transfer)))
(allow hyos_touchfeature sysfs_@V@ (dir (search)))
(allow hyos_touchfeature sysfs_@V@ (lnk_file (read getattr)))
(allow hyos_touchfeature sysfs_sec_touchscreen (dir (search)))
(allow hyos_touchfeature sysfs_sec_touchscreen (file (ioctl read getattr lock map open watch watch_reads)))
(allow hyos_touchfeature sysfs_touchscreen_writable (file (ioctl read write getattr lock append map open watch watch_reads)))
(allow hyos_touchfeature logdw_socket_@V@ (sock_file (write)))
(allow hyos_touchfeature logd_@V@ (unix_dgram_socket (sendto)))
(allow hyos_touchfeature vendor_default_prop_@V@ (file (read getattr map open)))
; HyosTouchPower (D2TW) and HyosFodTouch run in system_server and write the same cmd node
(allow system_server_@V@ sysfs_sec_touchscreen (dir (search)))
(allow system_server_@V@ sysfs_sec_touchscreen (file (ioctl read getattr lock map open watch watch_reads)))
(allow system_server_@V@ sysfs_touchscreen_writable (file (ioctl read write getattr lock append map open watch watch_reads)))
; touch feature properties (ro.vendor.touchfeature.type...): the nezha type, a public vendor property
(type vendor_touchfeature_prop)
(roletype object_r vendor_touchfeature_prop)
(typeattributeset property_type (vendor_touchfeature_prop))
(typeattributeset vendor_property_type (vendor_touchfeature_prop))
(typeattributeset vendor_public_property_type (vendor_touchfeature_prop))
(allow vendor_init_@V@ vendor_touchfeature_prop (file (read getattr map open)))
(allow vendor_init_@V@ vendor_touchfeature_prop (property_service (set)))
(allow hyos_touchfeature vendor_touchfeature_prop (file (read getattr map open)))
(allow system_server_@V@ vendor_touchfeature_prop (file (read getattr map open)))
(allow system_app_@V@ vendor_touchfeature_prop (file (read getattr map open)))
(allow platform_app_@V@ vendor_touchfeature_prop (file (read getattr map open)))
(allow surfaceflinger_@V@ vendor_touchfeature_prop (file (read getattr map open)))
(allow shell_@V@ vendor_touchfeature_prop (file (read getattr map open)))
; HYOS990-TOUCHFEATURE-END
CIL
grep -q '^vendor\.xiaomi\.hw\.touchfeature\.ITouchFeature/default ' "$sc" && fail 'ITouchFeature service context already present.'
printf 'vendor.xiaomi.hw.touchfeature.ITouchFeature/default u:object_r:hyos_touchfeature_service:s0\n' >> "$sc"
# nezha's vendor_property_contexts entries for the touch feature properties
props=$(cat <<'PC'
vendor.touchfeature. u:object_r:vendor_touchfeature_prop:s0
ro.vendor.touchfeature.type u:object_r:vendor_touchfeature_prop:s0
persist.vendor.touchfeature. u:object_r:vendor_touchfeature_prop:s0
ro.vendor.touch.touchscheduler.enable u:object_r:vendor_touchfeature_prop:s0
ro.vendor.touch.touchflinger.enable u:object_r:vendor_touchfeature_prop:s0
PC
)
while read -r key _; do
    awk -v k="$key" '$1 == k { f = 1 } END { exit !f }' "$pc" && fail "property context already present: $key"
done <<< "$props"
printf '%s\n' "$props" >> "$pc"
