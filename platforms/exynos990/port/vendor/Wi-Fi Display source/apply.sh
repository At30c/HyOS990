#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# HyOS990 Wi-Fi Display source on the LineageOS 24.0 vendor:
# - hyos_wfd SELinux domain for the session service: transition from init; binder through
#   servicemanager with its own service type for the four instances (vendor_service_contexts);
#   binder and fds both ways with HyperOS's wfdservice64 (vendor_wfdservice, a system_ext type
#   reached through the system_ext mapping); the RGBA capture buffers of the graphics allocator;
#   the MFC encoder node (video_device) and ION (bitstream buffers); the RTSP listener (TCP 7236)
#   and the RTP sender (UDP); logd;
# - the "wfd" audio HAL module in hal_audio_default sends PCM to the service over the abstract
#   datagram socket @hyos_wfd_audio;
# - wfd_audio_policy_configuration.xml joins the audio policy modules, so the WFD proxy output
#   (AUDIO_DEVICE_OUT_PROXY) that wfdservice64 connects during a cast exists.
# Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil sc=$sel/vendor_service_contexts pub=$sel/plat_pub_versioned.cil
[[ -f $cil && -f $sc && -f $pub ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-WFD' "$cil" && fail 'hyos_wfd rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
[[ $v =~ ^[0-9]+$ ]] || fail "unexpected platform policy version: $v"
for t in init binder_device servicemanager video_device ion_device node port logdw_socket logd; do
    grep -qE "\((type|typeattribute) ${t}_$v\)" "$pub" || fail "platform type missing: ${t}_$v"
done
map="$HYOS_PORT_DIR/system_ext/etc/selinux/mapping/$v.cil"
grep -qE "\(typeattribute vendor_wfdservice_$v\)" "$map" 2>/dev/null ||
    fail "vendor_wfdservice_$v missing from the system_ext mapping (HyperOS wfdservice64 policy)."
for t in hal_audio_default hal_graphics_allocator_default; do
    grep -qE "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-WFD-BEGIN (port/vendor/Wi-Fi Display source)
(type hyos_wfd)
(roletype object_r hyos_wfd)
(type hyos_wfd_exec)
(roletype object_r hyos_wfd_exec)
(type hyos_wfd_service)
(roletype object_r hyos_wfd_service)
(typeattributeset domain (hyos_wfd))
(typeattributeset file_type (hyos_wfd_exec))
(typeattributeset exec_type (hyos_wfd_exec))
(typeattributeset vendor_file_type (hyos_wfd_exec))
(typeattributeset service_manager_type (hyos_wfd_service))
(allow init_@V@ hyos_wfd_exec (file (read getattr map execute open)))
(allow init_@V@ hyos_wfd (process (transition)))
(allow init_@V@ hyos_wfd (process (siginh rlimitinh)))
(dontaudit init_@V@ hyos_wfd (process (noatsecure)))
(allow hyos_wfd hyos_wfd_exec (file (read getattr map execute open entrypoint)))
(typetransition init_@V@ hyos_wfd_exec process hyos_wfd)
(allow hyos_wfd binder_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hyos_wfd servicemanager_@V@ (binder (call transfer)))
(allow hyos_wfd servicemanager_@V@ (fd (use)))
(allow servicemanager_@V@ hyos_wfd (binder (call transfer)))
(allow servicemanager_@V@ hyos_wfd (dir (search)))
(allow servicemanager_@V@ hyos_wfd (file (read open getattr)))
(allow servicemanager_@V@ hyos_wfd (process (getattr)))
(allow hyos_wfd hyos_wfd_service (service_manager (add find)))
(allow vendor_wfdservice_@V@ hyos_wfd_service (service_manager (find)))
(allow vendor_wfdservice_@V@ hyos_wfd (binder (call transfer)))
(allow hyos_wfd vendor_wfdservice_@V@ (binder (call transfer)))
(allow vendor_wfdservice_@V@ hyos_wfd (fd (use)))
(allow hyos_wfd vendor_wfdservice_@V@ (fd (use)))
(allow hyos_wfd hal_graphics_allocator_default (fd (use)))
(allow hyos_wfd video_device_@V@ (chr_file (ioctl read write getattr open map)))
(allow hyos_wfd ion_device_@V@ (chr_file (ioctl read getattr open)))
(allow hyos_wfd self (tcp_socket (create bind listen accept connect read write getattr setattr getopt setopt shutdown ioctl)))
(allow hyos_wfd self (udp_socket (create bind connect read write getattr setattr getopt setopt shutdown ioctl)))
(allow hyos_wfd port_@V@ (tcp_socket (name_bind)))
(allow hyos_wfd port_@V@ (udp_socket (name_bind)))
(allow hyos_wfd node_@V@ (tcp_socket (node_bind)))
(allow hyos_wfd node_@V@ (udp_socket (node_bind)))
(allow hyos_wfd self (unix_dgram_socket (create bind read getattr setattr getopt setopt)))
(allow hal_audio_default self (unix_dgram_socket (create connect write getattr getopt setopt)))
(allow hal_audio_default hyos_wfd (unix_dgram_socket (sendto)))
(allow hyos_wfd logdw_socket_@V@ (sock_file (write)))
(allow hyos_wfd logd_@V@ (unix_dgram_socket (sendto)))
; HYOS990-WFD-END
CIL
for name in IWifiDisplaySession IWifiDisplaySessionVideoTrack IWifiDisplaySessionAudioTrack \
            IWifiDisplaySessionImageTrack; do
    instance="vendor.qti.hardware.wifidisplaysession_aidl.$name/default"
    grep -q "^${instance//./\\.} " "$sc" && fail "service context already present: $instance"
    printf '%s u:object_r:hyos_wfd_service:s0\n' "$instance" >> "$sc"
done

# Audio policy: the "wfd" module beside r_submix. The fragment is installed here, not by
# compile.sh: apply.sh runs in the patches stage, before the apps stage builds.
root=${HYOS_ROOT_DIR:-$(cd -- "$HYOS_MODULE_DIR/../../../../.." && pwd)}
fragment="$root/modules/exynos990/wfd/audio_hal/wfd_audio_policy_configuration.xml"
policy="$HYOS_PARTITION_DIR/etc/audio_policy_configuration.xml"
[[ -f $policy ]] || fail 'audio policy missing.'
[[ -f $fragment ]] || fail "wfd audio policy module missing: $fragment"
grep -q 'wfd_audio_policy_configuration.xml' "$policy" && fail 'wfd audio module already included.'
install -m 0644 -- "$fragment" "$HYOS_PARTITION_DIR/etc/wfd_audio_policy_configuration.xml"
anchor='<xi:include href="r_submix_audio_policy_configuration.xml"/>'
[[ $(grep -c "$anchor" "$policy") == 1 ]] || fail 'r_submix include not found once in the audio policy.'
sed -i "s|^\( *\)$anchor|&\n\1<!-- HyOS990: Wi-Fi Display audio (port/vendor/Wi-Fi Display source) -->\n\1<xi:include href=\"wfd_audio_policy_configuration.xml\"/>|" "$policy"
grep -q 'href="wfd_audio_policy_configuration.xml"' "$policy" || fail 'audio policy include not added.'
printf -- '- Wi-Fi Display: hyos_wfd domain, 4 service contexts, wfd audio policy module\n' >&2
