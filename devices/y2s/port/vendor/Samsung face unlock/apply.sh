#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# SELinux and service contexts of the Samsung face unlock on the LineageOS 24.0 vendor policy:
# - the face HAL runs in hal_face_default (file_contexts.txt), which the vendor policy already has as
#   a hal_face server (hal_face_hwservice, face_vendor_data_file); its Samsung interface
#   ISehBiometricsFace gets hal_face_hwservice in vendor_hwservice_contexts;
# - TEEGRIS through libteecl (/dev/tzdev, tz_user_device, like the fingerprint HAL) and the secure
#   camera memory (/dev/s5p-smem, secmem_device);
# - a camera client of cameraserver through the HIDL android.frameworks.cameraservice (find and
#   binder both ways, passing fds);
# - the secure camera provider ICameraProvider/internal/1 (hyos_micam_service, hal_camera_default) as
#   hal_camera_service, and its interface line in hyos990-micam.rc.
# TEST BUILD (25/12/2026): hal_face_default is permissive, so a first enrollment and unlock log every
# AVC; those become rules here before a release.
# Platform types carry the vendor policy version.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
sel="$HYOS_PARTITION_DIR/etc/selinux"
cil=$sel/vendor_sepolicy.cil fc=$sel/vendor_file_contexts sc=$sel/vendor_service_contexts
hc=$sel/vendor_hwservice_contexts rc="$HYOS_PARTITION_DIR/etc/init/hyos990-micam.rc"
[[ -f $cil && -f $fc && -f $sc && -f $hc ]] || fail 'vendor policy or contexts missing.'
[[ -f $rc ]] || fail 'hyos990-micam.rc missing (vendor/Xiaomi MIVI camera).'
grep -q 'HYOS990-FACE' "$cil" && fail 'face unlock rules already present (applied twice?)'
v=$(tr -d '[:space:]' < "$sel/plat_sepolicy_vers.txt"); v=${v//./_}
for t in cameraserver fwk_camera_hwservice; do
    grep -q "[( ]${t}_$v[) ]" "$sel/plat_pub_versioned.cil" || fail "platform type missing: ${t}_$v"
done
for t in hal_face_default hal_face_default_exec tz_user_device secmem_device hal_camera_default; do
    grep -Eq "\(type $t\)" "$cil" || fail "vendor type missing: $t"
done
sed "s/@V@/$v/g" >> "$cil" <<'CIL'
; HYOS990-FACE-BEGIN (devices/y2s/port/vendor/Samsung face unlock)
(allow hal_face_default tz_user_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default secmem_device (chr_file (ioctl read write getattr lock append map open)))
(allow hal_face_default fwk_camera_hwservice_@V@ (hwservice_manager (find)))
(allow hal_face_default cameraserver_@V@ (binder (call transfer)))
(allow cameraserver_@V@ hal_face_default (binder (call transfer)))
(allow hal_face_default cameraserver_@V@ (fd (use)))
(allow cameraserver_@V@ hal_face_default (fd (use)))
(typepermissive hal_face_default)
; HYOS990-FACE-END
CIL
face='/vendor/bin/hw/vendor\.samsung\.hardware\.biometrics\.face@2\.0-service'
grep -qF "$face " "$fc" && fail 'face HAL context already present.'
printf '%s u:object_r:hal_face_default_exec:s0\n' "$face" >> "$fc"
grep -q '^vendor\.samsung\.hardware\.biometrics\.face::' "$hc" && fail 'ISehBiometricsFace context already present.'
printf 'vendor.samsung.hardware.biometrics.face::ISehBiometricsFace u:object_r:hal_face_hwservice:s0\n' >> "$hc"
grep -q 'ICameraProvider/internal/1 ' "$sc" && fail 'internal/1 service context already present.'
printf 'android.hardware.camera.provider.ICameraProvider/internal/1 u:object_r:hal_camera_service:s0\n' >> "$sc"
grep -q 'ICameraProvider/internal/1$' "$rc" && fail 'internal/1 already in hyos990-micam.rc.'
sed -i 's#^\(    interface aidl android\.hardware\.camera\.provider\.ICameraProvider/internal/0\)$#\1\n    interface aidl android.hardware.camera.provider.ICameraProvider/internal/1#' "$rc"
grep -q 'ICameraProvider/internal/1$' "$rc" || fail 'could not add internal/1 to hyos990-micam.rc.'
