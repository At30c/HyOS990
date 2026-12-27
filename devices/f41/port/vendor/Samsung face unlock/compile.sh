#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the Samsung face engine of blobs/f41 (libFaceService.so of F415FXXS3CXD1 with its libraries, the vendor
# camera NDK, the HIDL interface libraries the LineageOS f41 vendor lacks), the Android 12 VNDK libraries it was built
# against (libstagefright_foundation as libsecfr_foundation.so, libhidlmemory, android.hidl.memory.token@1.0), the
# HyOS990 AIDL face HAL that drives it (scripts/face_hal_build.sh, linked against those files) and the LineageOS
# Samsung camera provider rebuilt for the secure face camera (scripts/camera_provider_build.sh). The stock HIDL
# service of the firmware is not installed.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
port=${HYOS_PORT_DIR%/fs}
blobs=$(bash "$ROOT/scripts/blobs.sh" path f41 2>/dev/null) || fail 'blobs of f41 not fetched (scripts/blobs.sh fetch f41).'
out="$HYOS_OUTPUT_DIR/vendor"
mkdir -p "$out/bin/hw" "$out/lib64" "$out/etc/hyos_face" "$out/etc/init" "$out/etc/vintf/manifest"
new_lib() { # FILE [NAME]: a library the vendor must not have yet
    local name=${2:-${1##*/}}
    [[ ! -e $port/fs/vendor/lib64/$name ]] || fail "vendor/lib64/$name already exists in the vendor."
    install -m 0644 -- "$1" "$out/lib64/$name"
}
for lib in libFaceService libsecfr_engine libsecfr_model vendor.samsung.hardware.biometrics.face@2.0 \
           android.hardware.biometrics.face@1.0 libcamera2ndk_vendor android.hidl.allocator@1.0; do
    new_lib "$blobs/vendor/lib64/$lib.so"
done
for lib in "$blobs"/system/system/lib64/android.frameworks.cameraservice.*.so; do new_lib "$lib"; done
install -m 0644 -- "$blobs/device-blob.conf" "$out/etc/hyos_face/f41-blob.conf"

# Android 12 VNDK libraries of the stock VNDK APEX (payload read without mounting, debugfs): the HAL was built
# against its libstagefright_foundation (AHandler/AMessage layout; with the newer LineageOS one the S20+ HAL read a
# corrupt pointer, docs/face-unlock.md layer 3), installed as libsecfr_foundation.so with its SONAME and the
# dependency of the two face libraries renamed in place (LD_LIBRARY_PATH is dropped under AT_SECURE); libhidlmemory
# and android.hidl.memory.token@1.0 (the HIDL shared memory of the preview frames) are not in this vendor.
apex="$blobs/system/system/apex/com.android.vndk.current.apex"
[[ -f $apex ]] || fail 'com.android.vndk.current.apex missing from blobs/f41 (scripts/blobs.sh fetch f41).'
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
unzip -p -- "$apex" apex_payload.img > "$tmp/payload.img"
while read -r sha name; do
    debugfs -R "dump /lib64/$name $tmp/$name" "$tmp/payload.img" >/dev/null 2>&1
    [[ -f $tmp/$name && $(sha256sum < "$tmp/$name" | cut -d' ' -f1) == "$sha" ]] ||
        fail "the Android 12 $name of the VNDK APEX is not the expected one."
done <<'L'
09b6b297452dc57774756699e6d5d3251aa7e03f585877370d2c3cf0b361237b libstagefright_foundation.so
05beea3d604c0df80ddbc9952946a8ff5e8f04a7cf0b4145606439e860f17aba libhidlmemory.so
d9c76db27909c5e14d2f33b267985a7831de05eb932afee20fb66ce4dd41a91b android.hidl.memory.token@1.0.so
L
new_lib "$tmp/libstagefright_foundation.so" libsecfr_foundation.so
new_lib "$tmp/libhidlmemory.so"
new_lib "$tmp/android.hidl.memory.token@1.0.so"
for f in libsecfr_foundation.so libFaceService.so libcamera2ndk_vendor.so; do
    perl -0777 -pi -e '
        my $n = s{\0libstagefright_foundation\.so\0}{"\0libsecfr_foundation.so" . ("\0" x 7)}ge;
        $n == 1 or die "libstagefright_foundation.so occurs $n times, expected once\n";' "$out/lib64/$f" ||
        fail "$f: the libstagefright_foundation.so name could not be replaced."
    grep -qa 'libstagefright_foundation\.so' "$out/lib64/$f" && fail "$f still names libstagefright_foundation.so."
done

# The HyOS990 face HAL (docs/face-hal.md), linked against the engine files installed above.
bash "$ROOT/scripts/face_hal_build.sh" "$HYOS_DEVICE" --port-dir "$port" --extra-libs "$out/lib64" >&2
hal="$HYOS_OUT_DIR/face-hal/$HYOS_DEVICE/current"
install -m 0755 -- "$hal/vendor/bin/hw/android.hardware.biometrics.face-service.hyos" "$out/bin/hw/"
install -m 0644 -- "$hal/vendor/etc/init/android.hardware.biometrics.face-service.hyos.rc" "$out/etc/init/"
install -m 0644 -- "$hal/vendor/etc/vintf/manifest/android.hardware.biometrics.face-service.hyos.xml" \
    "$out/etc/vintf/manifest/"
for f in ORIGIN.txt NOTICE; do
    [[ ! -f $hal/$f ]] || install -m 0644 -- "$hal/$f" "$out/etc/hyos_face/face-hal-$f"
done

# The LineageOS Samsung camera provider (one executable; the vendor camera.device-impl.samsung.so stays unused) with the
# Samsung session keys in android.request.availableSessionKeys and
# without CPU usage on the protected buffers of the secure face shot modes (docs/face-unlock.md, layers 4 and 6).
bash "$ROOT/scripts/camera_provider_build.sh" "$HYOS_DEVICE" --port-dir "$port" >&2
provider="$HYOS_OUT_DIR/camera-provider/$HYOS_DEVICE/current"
install -m 0755 -- "$provider/vendor/bin/hw/android.hardware.camera.provider-service.samsung" "$out/bin/hw/"
for f in ORIGIN.txt NOTICE; do
    [[ ! -f $provider/$f ]] || install -m 0644 -- "$provider/$f" "$out/etc/hyos_face/camera-provider-$f"
done
printf -- '- Face unlock: HyOS990 face HAL over the Samsung engine (%s) and the rebuilt camera provider installed.\n' \
    "$(sed -n 's/^VERSION=//p' "$blobs/device-blob.conf")" >&2
