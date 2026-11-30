#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# hyos_esim SELinux domain for /vendor/bin/hyos_esim, with only what the service uses: transition
# from init, an AIDL client over /dev/binder (sehradio_aidl.cpp): binder and servicemanager, the
# find on the Samsung radio service type and binder calls to rild (libril_sem hosts
# ISehRadioBridge), reading the radio_prop properties (gsm.sim.state, ril.simslottype2,
# persist.radio.esim.slotswitch) and writing to logd. Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
cil="$HYOS_PARTITION_DIR/etc/selinux/vendor_sepolicy.cil"
fc="$HYOS_PARTITION_DIR/etc/selinux/vendor_file_contexts"
[[ -f $cil && -f $fc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-ESIM' "$cil" && fail 'hyos_esim rules already present (applied twice?)'
grep -Eq '\((type|typeattribute) hyos_esim(_exec)?\)' "$cil" && fail 'hyos_esim type already declared in the vendor.'
v=$(tr -d '[:space:]' < "$HYOS_PARTITION_DIR/etc/selinux/plat_sepolicy_vers.txt")
v=${v//./_}
for t in init binder_device servicemanager hal_radio_service radio_prop logdw_socket logd; do
    grep -q "[( ]${t}_$v[) ]" "$HYOS_PARTITION_DIR/etc/selinux/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
grep -Eq '\(type rild\)' "$cil" || fail 'rild domain missing from the vendor policy.'
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-ESIM-BEGIN (port/vendor/eSIM on slot 2, LineageOS vendor base)
(type hyos_esim)
(roletype object_r hyos_esim)
(type hyos_esim_exec)
(roletype object_r hyos_esim_exec)
(typeattributeset domain (hyos_esim))
(typeattributeset file_type (hyos_esim_exec))
(typeattributeset exec_type (hyos_esim_exec))
(typeattributeset vendor_file_type (hyos_esim_exec))
(allow init_@V@ hyos_esim_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_esim (process (transition)))
(allow init_@V@ hyos_esim (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_esim (process (noatsecure)))
(allow hyos_esim hyos_esim_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_esim_exec process hyos_esim)
(allow hyos_esim binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_esim servicemanager_@V@ (binder (call transfer)))
(allow hyos_esim servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_esim (binder (call transfer)))
(allow servicemanager_@V@ hyos_esim (dir (search)))
(allow servicemanager_@V@ hyos_esim (file (read open getattr)))
(allow servicemanager_@V@ hyos_esim (process (getattr)))
(allow hyos_esim hal_radio_service_@V@ (service_manager (find)))
(allow hyos_esim rild (binder (call transfer)))
(allow rild hyos_esim (binder (call transfer)))
(allow hyos_esim rild (fd (use)))
(allow hyos_esim radio_prop_@V@ (file (read getattr map open)))
(allow hyos_esim logdw_socket_@V@ (sock_file (write)))
(allow hyos_esim logd_@V@ (unix_dgram_socket (sendto)))
; HYOS990-ESIM-END
CIL
grep -q '^/vendor/bin/hyos_esim ' "$fc" && fail '/vendor/bin/hyos_esim context already present.'
printf '/vendor/bin/hyos_esim u:object_r:hyos_esim_exec:s0\n' >> "$fc"
