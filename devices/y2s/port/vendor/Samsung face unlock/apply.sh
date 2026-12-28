#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SELinux and service contexts of the face unlock (HyOS990 AIDL face HAL over the Samsung engine) on the LineageOS
# 24.0 vendor policy:
# - the face HAL runs in hal_face_default (file_contexts.txt), which the vendor and platform policies already have as
#   a hal_face server (IFace/default hal_face_service, callbacks into system_server, face_vendor_data_file);
# - the enrollment preview: the HAL draws into the Surface of the Settings screen (binder calls and fds of the
#   system and platform apps, whose buffer queue it is, and the release fences that queue hands back with the next
#   buffer, which SurfaceFlinger or the composer created; without them the M21s preview froze after one frame);
# - TEEGRIS through libteecl (/dev/tzdev, tz_user_device, like the fingerprint HAL) and the secure
#   camera memory (/dev/s5p-smem, secmem_device);
# - a camera client of cameraserver through the HIDL android.frameworks.cameraservice (find and
#   binder both ways, passing fds);
# - the secure camera provider ICameraProvider/internal/1 (hyos_micam_service, hal_camera_default) as
#   hal_camera_service, and its interface line in hyos990-micam.rc.
# The grants follow the stock S20+ vendor policy for hal_face_default (G986BXXSDEVB1), with the types of
# this vendor: TEEGRIS (tz_user_device, tee_device, tee_efs_file, vendor.tzdaemon), the secure memory,
# the camera client (cameraserver, the HIDL token manager for the image reader's producer, the graphics
# mapper; graphics allocator client through halclientdomain + hal_graphics_allocator_client, as the
# hal_client_domain macro does: the platform neverallows let only those domains find the allocator; and
# hal_allocator_client, the HIDL memory allocator and mapper of the enrollment preview frames: without it
# every frame failed, "ashmem alloc fail"), the face data directory (the HAL keeps a backup directory, bk,
# in it) and the camera properties; plus ro.vendor.hyos.face_dev (props.txt), its own type
# vendor_hyos_face_prop. The
# first enrollment and unlock with the Samsung HIDL service (25/12/2026) ran with the domain permissive; the kernel dropped most AVCs
# (rate limit), so the stock recipe is the reference and the domain is enforcing.
# Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
pc=$sel/vendor_property_contexts rc="$HYOS_PARTITION_DIR/etc/init/hyos990-micam.rc"
[[ -f $cil && -f $fc && -f $sc && -f $pc ]] || fail 'vendor policy or contexts missing.'
[[ -f $rc ]] || fail 'hyos990-micam.rc missing (vendor/Xiaomi MIVI camera).'
grep -q 'HYOS990-FACE' "$cil" && fail 'face unlock rules already present (applied twice?)'
grep -q '(type vendor_hyos_face_prop)' "$cil" && fail 'vendor_hyos_face_prop already declared.'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in system_app platform_app surfaceflinger cameraserver fwk_camera_hwservice hidl_token_hwservice hal_graphics_mapper_hwservice tee_device \
         face_vendor_data_file exported_camera_prop camera_config_prop vendor_init; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for a in halclientdomain hal_graphics_allocator_client hal_allocator_client; do
    grep -q "(typeattribute $a)" "$sel/plat_pub_versioned.cil" || fail "platform attribute missing: $a"
done
for t in hal_face_default hal_face_default_exec hal_graphics_composer_default tz_user_device secmem_device hal_camera_default \
         tee_efs_file vendor_tzdaemon_prop; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-FACE-BEGIN (devices/y2s/port/vendor/Samsung face unlock)
(type vendor_hyos_face_prop)
(roletype object_r vendor_hyos_face_prop)
(typeattributeset property_type (vendor_hyos_face_prop))
(typeattributeset vendor_property_type (vendor_hyos_face_prop))
(typeattributeset vendor_internal_property_type (vendor_hyos_face_prop))
(allow vendor_init_@V@ vendor_hyos_face_prop (property_service (set)))
(allow vendor_init_@V@ vendor_hyos_face_prop (file (read getattr map open)))
(allow hal_face_default vendor_hyos_face_prop (file (read getattr map open)))
(allow hal_face_default tz_user_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default tee_device_@V@ (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default secmem_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default tee_efs_file (dir (search)))
(allow hal_face_default vendor_tzdaemon_prop (file (read getattr map open)))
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
grep -q '^ro\.vendor\.hyos\.face_dev[[:space:]]' "$pc" && fail 'ro.vendor.hyos.face_dev context already present.'
printf 'ro.vendor.hyos.face_dev u:object_r:vendor_hyos_face_prop:s0 exact string\n' >> "$pc"
face='/vendor/bin/hw/android\.hardware\.biometrics\.face-service\.hyos'
grep -qF "$face " "$fc" && fail 'face HAL context already present.'
printf '%s u:object_r:hal_face_default_exec:s0\n' "$face" >> "$fc"
grep -q 'ICameraProvider/internal/1 ' "$sc" && fail 'internal/1 service context already present.'
printf 'android.hardware.camera.provider.ICameraProvider/internal/1 u:object_r:hal_camera_service:s0\n' >> "$sc"
grep -q 'ICameraProvider/internal/1$' "$rc" && fail 'internal/1 already in hyos990-micam.rc.'
sed -i 's#^\(    interface aidl android\.hardware\.camera\.provider\.ICameraProvider/internal/0\)$#\1\n    interface aidl android.hardware.camera.provider.ICameraProvider/internal/1#' "$rc"
grep -q 'ICameraProvider/internal/1$' "$rc" || fail 'could not add internal/1 to hyos990-micam.rc.'
