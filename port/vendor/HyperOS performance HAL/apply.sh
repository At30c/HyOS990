#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_perf SELinux domain for the perf HAL (LineageOS 24.0 vendor policy) and the device node:
# - transition from init; binder through servicemanager; its own service type for the two
#   instances (vendor_service_contexts), added by the service;
# - clients: every app (BoostFramework runs in app processes, e.g. the launcher and SecurityCenter
#   seen looking up IPerf on 27/11/2026), system_server, radio and the HyperOS vendor.perfservice
#   (system_ext): find and binder call;
# - cameraserver: its libgui lookup of vendor.perfservice stays denied, as on nezha (dontaudit);
# - /dev/hyperos_perf (hyperos_perf kernel driver) labeled hyos_perf_device, written only by the
#   HAL; ueventd makes it system:system 0660;
# - writing to logd. Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
uev="$HYOS_PARTITION_DIR/etc/ueventd.rc"
[[ -f $cil && -f $fc && -f $sc && -f $uev ]] || fail 'vendor policy, contexts or ueventd.rc missing.'
grep -q 'HYOS990-PERF' "$cil" && fail 'hyos_perf rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in init binder_device servicemanager system_server radio cameraserver logdw_socket logd; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-PERF-BEGIN (port/vendor/HyperOS performance HAL)
(type hyos_perf)
(roletype object_r hyos_perf)
(type hyos_perf_exec)
(roletype object_r hyos_perf_exec)
(type hyos_perf_service)
(roletype object_r hyos_perf_service)
(type hyos_perf_device)
(roletype object_r hyos_perf_device)
(typeattributeset domain (hyos_perf))
(typeattributeset file_type (hyos_perf_exec))
(typeattributeset exec_type (hyos_perf_exec))
(typeattributeset vendor_file_type (hyos_perf_exec))
(typeattributeset service_manager_type (hyos_perf_service))
(typeattributeset dev_type (hyos_perf_device))
(allow init_@V@ hyos_perf_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_perf (process (transition)))
(allow init_@V@ hyos_perf (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_perf (process (noatsecure)))
(allow hyos_perf hyos_perf_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_perf_exec process hyos_perf)
(allow hyos_perf binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_perf servicemanager_@V@ (binder (call transfer)))
(allow hyos_perf servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_perf (binder (call transfer)))
(allow servicemanager_@V@ hyos_perf (dir (search)))
(allow servicemanager_@V@ hyos_perf (file (read open getattr)))
(allow servicemanager_@V@ hyos_perf (process (getattr)))
(allow hyos_perf hyos_perf_service (service_manager (add find)))
(allow appdomain hyos_perf_service (service_manager (find)))
(allow system_server_@V@ hyos_perf_service (service_manager (find)))
(allow radio_@V@ hyos_perf_service (service_manager (find)))
(allow appdomain hyos_perf (binder (call transfer)))
(allow system_server_@V@ hyos_perf (binder (call transfer)))
(allow radio_@V@ hyos_perf (binder (call transfer)))
; vendor.perfservice (HyperOS system_ext, domain vendor_perfservice, defined unversioned in the
; system_ext policy) forwards BoostFramework hints to IPerf; it was denied finding it on 29/11/2026.
(allow vendor_perfservice hyos_perf_service (service_manager (find)))
(allow vendor_perfservice hyos_perf (binder (call transfer)))
; In cameraserver, the Xiaomi libgui extension (libguiextension::getPerfService, for
; MiSurfaceStub::notifyFrameSched) looks up vendor.perfservice (system_ext type vendor_perf_service);
; the nezha policy does not allow it either, so only the denial is hidden (8 a day in the 0.4.5 field
; check, 30/12/2026; the camera works the same with or without it, tested live on 31/12/2026).
(dontaudit cameraserver_@V@ vendor_perf_service (service_manager (find)))
(allow hyos_perf hyos_perf_device (chr_file (ioctl write getattr lock append map open)))
(allow hyos_perf logdw_socket_@V@ (sock_file (write)))
(allow hyos_perf logd_@V@ (unix_dgram_socket (sendto)))
; HYOS990-PERF-END
CIL
grep -qE '^/dev/hyperos_perf[[:space:]]' "$fc" && fail '/dev/hyperos_perf context already present.'
printf '/dev/hyperos_perf u:object_r:hyos_perf_device:s0\n' >> "$fc"
for s in vendor.qti.hardware.perf2.IPerf/default vendor.xiaomi.hardware.uniperf.IUniperf/default; do
    grep -q "^${s//./\\.} " "$sc" && fail "$s service context already present."
    printf '%s u:object_r:hyos_perf_service:s0\n' "$s" >> "$sc"
done
grep -q '^/dev/hyperos_perf ' "$uev" || printf '\n# HyOS990 hyperos_perf driver (port/vendor/HyperOS performance HAL)\n/dev/hyperos_perf 0660 system system\n' >> "$uev"
