#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SELinux for the Xiaomi MIVI camera provider on the LineageOS 24.0 vendor policy. The service runs
# in the domain of the provider it replaces, hal_camera_default (file_contexts.txt), which already
# has the Samsung camera HAL, the gralloc allocator, the GPU, the sensor service and
# vendor_camera_prop. Added here (from rodin's policy, docs/micam-adapter.md "What the HAL needs"):
# - IBGService/default (vendor.xiaomi.hardware.aidlbgservice), registered by the MIVI core: its own
#   service type; the camera app and the Gallery (platform_app, priv_app, system_app, and the
#   Android 17 targetSdk 36 domains platform_app_36 and priv_app_36, where the HyperOS camera app
#   runs: device run 06/12/2026, "denied { find }" from platform_app_36) find it and
#   talk binder with the provider both ways, passing fds; system_server and the camera clients
#   (cameraserver) find it too, as in rodin's policy (05/12/2026) (04/12/2026, test kit:
#   "denied { find } ... IBGService/default" from hyper_gallery_app, platform_app);
# - /data/vendor/camera (offline logs, DSAC storage): its own type, written by the provider;
# - persist.vendor.cameraid.* (the core writes persist.vendor.cameraid.totalnum) as
#   vendor_camera_prop, which the provider already sets;
# - IMiSysImpl/default (vendor.xiaomi.hardware.misys.common), our hyos_misys_service in the
#   provider's domain: its own service type, found by the same app domains (06/12/2026: "denied
#   { find }" from platform_app_36 and system_app, as default_android_service). Its files are the
#   provider's /data/vendor/camera type, so the domain gains no other file access.
# Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
pc=$sel/vendor_property_contexts
[[ -f $cil && -f $fc && -f $sc && -f $pc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-MICAM' "$cil" && fail 'MIVI camera rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init platform_app platform_app_36 priv_app priv_app_36 system_app system_server vendor_data_file; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for t in hal_camera_default hal_camera_default_exec vendor_camera_prop; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
grep -q "(hal_camera_client" "$sel/plat_pub_versioned.cil" || fail 'platform attribute missing: hal_camera_client'
apps=
for a in platform_app platform_app_36 priv_app priv_app_36 system_app; do
    t=${a}_$v
    apps+="(allow $t hyos_micam_bgservice (service_manager (find)))\n(allow $t hyos_misys_service (service_manager (find)))\n(allow $t hal_camera_default (binder (call transfer)))\n(allow hal_camera_default $t (binder (call transfer)))\n(allow $t hal_camera_default (fd (use)))\n(allow hal_camera_default $t (fd (use)))\n"
done
sed -e "s/@V@/$v/g" -e "s/^@APPS@\$/$apps/" >> "$cil" <<'CIL'
; HYOS990-MICAM-BEGIN (port/vendor/Xiaomi MIVI camera)
(type hyos_micam_bgservice)
(roletype object_r hyos_micam_bgservice)
(typeattributeset service_manager_type (hyos_micam_bgservice))
(allow hal_camera_default hyos_micam_bgservice (service_manager (add find)))
(allow system_server_@V@ hyos_micam_bgservice (service_manager (find)))
(allow hal_camera_client hyos_micam_bgservice (service_manager (find)))
(type hyos_misys_service)
(roletype object_r hyos_misys_service)
(typeattributeset service_manager_type (hyos_misys_service))
(allow hal_camera_default hyos_misys_service (service_manager (add find)))
; The MIVI core raises the priority of its request threads (binder threads of hyos_micam_service were
; denied sys_nice in the 0.4.5 field check, 30/12/2026).
(allow hal_camera_default self (capability (sys_nice)))
@APPS@
(type hyos_micam_data_file)
(roletype object_r hyos_micam_data_file)
(typeattributeset file_type (hyos_micam_data_file))
(typeattributeset data_file_type (hyos_micam_data_file))
(allow init_@V@ hyos_micam_data_file (dir (create search getattr setattr open read write add_name remove_name relabelto relabelfrom)))
(allow init_@V@ hyos_micam_data_file (file (getattr setattr relabelto relabelfrom)))
(allow init_@V@ vendor_data_file_@V@ (dir (relabelfrom)))
(allow init_@V@ vendor_data_file_@V@ (file (relabelfrom)))
(allow hal_camera_default vendor_data_file_@V@ (dir (search)))
(allow hal_camera_default hyos_micam_data_file (dir (create search getattr setattr open read write add_name remove_name rmdir)))
(allow hal_camera_default hyos_micam_data_file (file (create getattr setattr open read write append map lock unlink rename)))
; HYOS990-MICAM-END
CIL
grep -q '^/data/vendor/camera(' "$fc" && fail '/data/vendor/camera already labeled.'
printf '%s\n' '/data/vendor/camera(/.*)?          u:object_r:hyos_micam_data_file:s0' >> "$fc"
printf '%s\n' '/(vendor|system/vendor)/bin/hw/hyos_micam_service u:object_r:hal_camera_default_exec:s0' >> "$fc"
printf '%s\n' '/(vendor|system/vendor)/bin/hw/hyos_misys_service u:object_r:hal_camera_default_exec:s0' >> "$fc"
grep -q '^vendor\.xiaomi\.hardware\.aidlbgservice\.IBGService/default ' "$sc" && fail 'IBGService service context already present.'
printf 'vendor.xiaomi.hardware.aidlbgservice.IBGService/default u:object_r:hyos_micam_bgservice:s0\n' >> "$sc"
grep -q '^vendor\.xiaomi\.hardware\.misys\.common\.IMiSysImpl/default ' "$sc" && fail 'IMiSysImpl service context already present.'
printf 'vendor.xiaomi.hardware.misys.common.IMiSysImpl/default u:object_r:hyos_misys_service:s0\n' >> "$sc"
grep -q '^persist\.vendor\.cameraid\.' "$pc" && fail 'persist.vendor.cameraid. already labeled.'
printf 'persist.vendor.cameraid. u:object_r:vendor_camera_prop:s0\n' >> "$pc"
