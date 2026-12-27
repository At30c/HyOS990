#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SELinux and contexts of the face unlock (HyOS990 AIDL face HAL over the Samsung engine) on the LineageOS f41 vendor policy, after the stock F415FXXS3CXD1
# policy for hal_face_default (blobs/f41 vendor_sepolicy.cil) and the S20+ module (devices/y2s/port/vendor/Samsung face
# unlock), with this vendor's types:
# - the face HAL runs in hal_face_default (file_contexts.txt), a hal_face server of the vendor policy and platform
#   (IFace/default hal_face_service, callbacks into system_server, face_vendor_data_file);
# - TEEGRIS through libteecl (/dev/tzdev tz_user_device, tee_device, tee_efs_file, vendor.tzdaemon), the secure
#   camera memory (/dev/s5p-smem, secmem_device) and the system dma-buf heap (stock grant);
# - a camera client of cameraserver through the HIDL android.frameworks.cameraservice (find, binder both ways, fds),
#   the HIDL token manager, the graphics mapper, the graphics allocator (halclientdomain +
#   hal_graphics_allocator_client) and the HIDL memory allocator of the preview frames (hal_allocator_client);
# - the enrollment preview: the HAL draws into the Surface of the Settings screen (binder calls and fds of the
#   system and platform apps, whose buffer queue it is, and the release fences that queue hands back with the next
#   buffer, which SurfaceFlinger or the composer created: without them dequeueBuffer failed after the first frame
#   and the preview froze);
# - the face data directory, the camera properties and ro.hardware.chipname (props.txt; vendor_default_prop).
# The camera provider keeps its LineageOS domain and service (compile.sh only rebuilds it).
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts
[[ -f $cil && -f $fc ]] || fail 'vendor policy or contexts missing.'
grep -q 'HYOS990-FACE' "$cil" && fail 'face unlock rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in system_app platform_app surfaceflinger cameraserver fwk_camera_hwservice hidl_token_hwservice hal_graphics_mapper_hwservice tee_device \
         face_vendor_data_file exported_camera_prop camera_config_prop dmabuf_system_heap_device vendor_default_prop; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for a in halclientdomain hal_graphics_allocator_client hal_allocator_client; do
    grep -q "(typeattribute $a)" "$sel/plat_pub_versioned.cil" || fail "platform attribute missing: $a"
done
for t in hal_face_default hal_face_default_exec hal_graphics_composer_default tz_user_device secmem_device tee_efs_file vendor_tzdaemon_prop; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-FACE-BEGIN (devices/f41/port/vendor/Samsung face unlock)
(allow hal_face_default tz_user_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default tee_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default secmem_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default dmabuf_system_heap_device_@V@ (chr_file (ioctl read getattr lock map open)))
(allow hal_face_default tee_efs_file (dir (search)))
(allow hal_face_default vendor_tzdaemon_prop (file (read getattr map open)))
(allow hal_face_default vendor_default_prop_@V@ (file (read getattr map open)))
(allow hal_face_default fwk_camera_hwservice_@V@ (hwservice_manager (find)))
(allow hal_face_default hidl_token_hwservice_@V@ (hwservice_manager (find)))
(allow hal_face_default hal_graphics_mapper_hwservice_@V@ (hwservice_manager (find)))
(typeattributeset halclientdomain (hal_face_default))
(typeattributeset hal_graphics_allocator_client (hal_face_default))
(typeattributeset hal_allocator_client (hal_face_default))
(allow hal_face_default cameraserver_@V@ (binder (call transfer)))
(allow cameraserver_@V@ hal_face_default (binder (call transfer)))
(allow hal_face_default cameraserver_@V@ (fd (use)))
(allow cameraserver_@V@ hal_face_default (fd (use)))
(allow hal_face_default system_app_@V@ (binder (call transfer)))
(allow hal_face_default system_app_@V@ (fd (use)))
(allow hal_face_default platform_app_@V@ (binder (call transfer)))
(allow hal_face_default platform_app_@V@ (fd (use)))
(allow hal_face_default surfaceflinger_@V@ (fd (use)))
(allow hal_face_default hal_graphics_composer_default (fd (use)))
(allow hal_face_default face_vendor_data_file_@V@ (dir (ioctl read write create getattr setattr lock rename open add_name remove_name reparent search rmdir)))
(allow hal_face_default face_vendor_data_file_@V@ (file (ioctl read write create getattr setattr lock append map unlink rename open)))
(allow hal_face_default exported_camera_prop_@V@ (file (read getattr map open)))
(allow hal_face_default camera_config_prop_@V@ (file (read getattr map open)))
; HYOS990-FACE-END
CIL
face='/vendor/bin/hw/android\.hardware\.biometrics\.face-service\.hyos'
grep -qF "$face " "$fc" && fail 'face HAL context already present.'
printf '%s u:object_r:hal_face_default_exec:s0\n' "$face" >> "$fc"
