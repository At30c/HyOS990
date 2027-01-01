#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_micharge SELinux domain for the IMiCharge HAL (LineageOS 24.0 vendor policy):
# - transition from init; binder through servicemanager, with its own service type for the
#   instance (vendor_service_contexts) that the service adds;
# - clients of miui.util.IMiCharge (system_server, SecurityCenter as platform_app, PowerKeeper
#   and the other system/priv apps): find and binder calls (27/11/2026: "denied { find } ...
#   vendor.xiaomi.hardware.micharge.IMiCharge/default" from system_server, system_app and
#   platform_app with tcontext default_android_service);
# - the sec_battery nodes: read the battery power_supply attributes and the thermal_message
#   ones, write batt_full_capacity (labeled sysfs_battery_writable here, like wc_tx_en) and
#   wc_tx_en;
# - writing to logd. Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
[[ -f $cil && -f $fc && -f $sc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-MICHARGE' "$cil" && fail 'hyos_micharge rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init binder_device servicemanager system_server system_app platform_app priv_app sysfs \
         sysfs_batteryinfo sysfs_power sysfs_thermal logdw_socket logd; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for t in sysfs_battery sysfs_battery_writable; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
# The battery device is /devices/platform/battery on the LineageOS kernels: the Exynos 990 vendor labels its
# wc_tx_en there, the Exynos 9611 one the whole power_supply directory (27/12/2026).
grep -Eq '"/devices/platform/battery/power_supply(/battery/wc_tx_en)?"' "$cil" ||
    fail 'Samsung battery genfs (/devices/platform/battery/power_supply) missing: different battery path?'
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-MICHARGE-BEGIN (port/vendor/Xiaomi charge HAL)
(type hyos_micharge)
(roletype object_r hyos_micharge)
(type hyos_micharge_exec)
(roletype object_r hyos_micharge_exec)
(type hyos_micharge_service)
(roletype object_r hyos_micharge_service)
(typeattributeset domain (hyos_micharge))
(typeattributeset file_type (hyos_micharge_exec))
(typeattributeset exec_type (hyos_micharge_exec))
(typeattributeset vendor_file_type (hyos_micharge_exec))
(typeattributeset service_manager_type (hyos_micharge_service))
(allow init_@V@ hyos_micharge_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_micharge (process (transition)))
(allow init_@V@ hyos_micharge (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_micharge (process (noatsecure)))
(allow hyos_micharge hyos_micharge_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_micharge_exec process hyos_micharge)
(allow hyos_micharge binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_micharge servicemanager_@V@ (binder (call transfer)))
(allow hyos_micharge servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_micharge (binder (call transfer)))
(allow servicemanager_@V@ hyos_micharge (dir (search)))
(allow servicemanager_@V@ hyos_micharge (file (read open getattr)))
(allow servicemanager_@V@ hyos_micharge (process (getattr)))
(allow hyos_micharge hyos_micharge_service (service_manager (add find)))
(allow system_server_@V@ hyos_micharge_service (service_manager (find)))
(allow system_app_@V@ hyos_micharge_service (service_manager (find)))
(allow platform_app_@V@ hyos_micharge_service (service_manager (find)))
(allow priv_app_@V@ hyos_micharge_service (service_manager (find)))
(allow system_server_@V@ hyos_micharge (binder (call transfer)))
(allow system_app_@V@ hyos_micharge (binder (call transfer)))
(allow platform_app_@V@ hyos_micharge (binder (call transfer)))
(allow priv_app_@V@ hyos_micharge (binder (call transfer)))
(allow hyos_micharge system_server_@V@ (binder (call transfer)))
(allow hyos_micharge system_app_@V@ (binder (call transfer)))
(allow hyos_micharge platform_app_@V@ (binder (call transfer)))
(allow hyos_micharge priv_app_@V@ (binder (call transfer)))
(allow hyos_micharge sysfs_@V@ (dir (search read open getattr)))
(allow hyos_micharge sysfs_@V@ (lnk_file (read getattr)))
(allow hyos_micharge sysfs_@V@ (file (read open getattr)))
(allow hyos_micharge sysfs_batteryinfo_@V@ (dir (search read open getattr)))
(allow hyos_micharge sysfs_batteryinfo_@V@ (file (read open getattr)))
(allow hyos_micharge sysfs_power_@V@ (dir (search)))
(allow hyos_micharge sysfs_power_@V@ (file (read open getattr)))
(allow hyos_micharge sysfs_thermal_@V@ (dir (search)))
(allow hyos_micharge sysfs_thermal_@V@ (lnk_file (read getattr)))
(allow hyos_micharge sysfs_thermal_@V@ (file (read open getattr)))
(allow hyos_micharge sysfs_battery (dir (search read open getattr)))
(allow hyos_micharge sysfs_battery (file (read open getattr)))
(allow hyos_micharge sysfs_battery_writable (file (read write open getattr)))
(allow hyos_micharge logdw_socket_@V@ (sock_file (write)))
(allow hyos_micharge logd_@V@ (unix_dgram_socket (sendto)))
(genfscon sysfs "/devices/platform/battery/power_supply/battery/batt_full_capacity" (u object_r sysfs_battery_writable ((s0) (s0))))
(genfscon sysfs "/devices/platform/samsung_mobile_device/samsung_mobile_device:battery/power_supply/battery/batt_full_capacity" (u object_r sysfs_battery_writable ((s0) (s0))))
; HYOS990-MICHARGE-END
CIL
grep -q '^vendor\.xiaomi\.hardware\.micharge\.IMiCharge/default ' "$sc" && fail 'IMiCharge service context already present.'
printf 'vendor.xiaomi.hardware.micharge.IMiCharge/default u:object_r:hyos_micharge_service:s0\n' >> "$sc"
# Wireless charging (01/01/2027): the HAL offers Qi charging and PowerShare (reverse) only with --wireless, passed
# here when device.conf declares WIRELESS_CHARGING=yes. sec_battery registers the wireless power supply and wc_tx_en
# on Samsung phones without a coil too, and the M21s showed the SecurityCenter reverse charging group.
rc=$HYOS_PARTITION_DIR/etc/init/hyos990-micharge.rc
svc='service vendor.hyos-micharge /vendor/bin/hw/vendor.xiaomi.hardware.micharge-service.hyos990'
grep -qxF "$svc" "$rc" || fail "init service line not found in $rc."
if [[ ${HYOS_DEV_WIRELESS_CHARGING:-} == yes ]]; then
    sed -i "s#^$svc\$#$svc --wireless#" "$rc"
    grep -qxF "$svc --wireless" "$rc" || fail '--wireless not added to the init service.'
fi
