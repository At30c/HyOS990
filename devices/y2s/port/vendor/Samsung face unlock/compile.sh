#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Installs the Samsung face engine of blobs/y2s (libFaceService.so of G986BXXSNHYB1 with its libraries, the vendor
# camera NDK and the HIDL interface libraries the LineageOS vendor lacks, all in the vendor, plus the Android 13
# libstagefright_foundation it was built against, as libsecfr_foundation.so, and its camera configuration library
# reading ro.vendor.hyos.face_dev), the HyOS990 AIDL face HAL that drives it (scripts/face_hal_build.sh, linked against
# those files; docs/face-hal.md), and builds the HyOS990 secure camera provider against this port
# (scripts/seccam_build.sh, modules/exynos990/seccam), which hyos_micam_service loads at start. The stock HIDL service
# of the firmware is not installed.
set -Eeuo pipefail
fail() { printf 'Error: %s\n' "$*" >&2; exit 1; }
ROOT=${HYOS_ROOT_DIR:?}
port=${HYOS_PORT_DIR%/fs}
blobs=$(bash "$ROOT/scripts/blobs.sh" path y2s 2>/dev/null) || fail 'blobs of y2s not fetched (scripts/blobs.sh fetch y2s).'
out="$HYOS_OUTPUT_DIR/vendor"
mkdir -p "$out/bin/hw" "$out/lib64" "$out/etc/hyos_face" "$out/etc/init" "$out/etc/vintf/manifest"
for lib in "$blobs"/vendor/lib64/*.so "$blobs"/system/system/lib64/*.so; do
    [[ ! -e $port/fs/vendor/lib64/${lib##*/} ]] || fail "vendor/lib64/${lib##*/} already exists in the vendor."
    install -m 0644 -- "$lib" "$out/lib64/"
done
install -m 0644 -- "$blobs/device-blob.conf" "$out/etc/hyos_face/y2s-blob.conf"

# The HAL was built against the Android 13 VNDK libstagefright_foundation (AHandler/AMessage layout); with
# the LineageOS 24.0 one its camera client crashed. The Android 13 library of the stock VNDK APEX (payload
# read without mounting, debugfs) is installed as libsecfr_foundation.so (its SONAME renamed too), and the
# two face libraries that need it (libFaceService, libcamera2ndk_vendor, both only used by this HAL) name it
# instead. LD_LIBRARY_PATH cannot do it: the domain transition starts the HAL in secure mode (AT_SECURE),
# the linker drops the variable, and the platform neverallows noatsecure from init (test vendor 6 and 7,
# 25/12/2026). Each name is replaced in place in .dynstr, shorter and NUL-padded, where it occurs once.
apex="$blobs/system/system/apex/com.android.vndk.current.apex"
foundation_sha=1e922d7eefb2340b326630abd189f21fe5a1708a583804c71f2cfbbd8e6462ac
[[ -f $apex ]] || fail 'com.android.vndk.current.apex missing from blobs/y2s (scripts/blobs.sh fetch y2s).'
tmp=$(mktemp -d); trap 'rm -rf -- "$tmp"' EXIT
unzip -p -- "$apex" apex_payload.img > "$tmp/payload.img"
debugfs -R "dump /lib64/libstagefright_foundation.so $tmp/foundation.so" "$tmp/payload.img" >/dev/null 2>&1
[[ -f $tmp/foundation.so && $(sha256sum < "$tmp/foundation.so" | cut -d' ' -f1) == "$foundation_sha" ]] ||
    fail 'the Android 13 libstagefright_foundation.so of the VNDK APEX is not the expected one.'
[[ ! -e $port/fs/vendor/lib64/libsecfr_foundation.so ]] || fail 'vendor/lib64/libsecfr_foundation.so already exists.'
install -m 0644 -- "$tmp/foundation.so" "$out/lib64/libsecfr_foundation.so"
for f in libsecfr_foundation.so libFaceService.so libcamera2ndk_vendor.so; do
    perl -0777 -pi -e '
        my $n = s{\0libstagefright_foundation\.so\0}{"\0libsecfr_foundation.so" . ("\0" x 7)}ge;
        $n == 1 or die "libstagefright_foundation.so occurs $n times, expected once\n";' "$out/lib64/$f" ||
        fail "$f: the libstagefright_foundation.so name could not be replaced."
    grep -qa 'libstagefright_foundation\.so' "$out/lib64/$f" && fail "$f still names libstagefright_foundation.so."
done

# libsecfr_model.so picks the face camera configuration by ro.product.vendor.device: only the exact names
# of the Exynos 990/2100 phones with dual pixel PDAF (x1s, y2s, c1s, c2s, o1s, t2s) get the secure RGB +
# 2PD configuration, whose depth frame the SEC_FR trusted app needs (without it every enrollment frame is
# refused: "invalid 3Dimage data"). HyperOS sets that property to mivendor, so the library reads
# ro.vendor.hyos.face_dev (props.txt) instead: the name string is replaced in place, shorter and
# NUL-terminated, at the offset of the stock build.
model="$out/lib64/libsecfr_model.so" model_offset=$((0x7457))
model_sha=db9face87fae4a2a17acf2154d6ea367e546686d5bc3f9152144f0c2e9f15dcd
[[ $(sha256sum < "$model" | cut -d' ' -f1) == "$model_sha" ]] || fail 'libsecfr_model.so is not the expected stock build.'
cmp -s <(dd if="$model" bs=1 skip=$model_offset count=25 status=none) <(printf 'ro.product.vendor.device\0') ||
    fail 'libsecfr_model.so: the device property name is not at the expected offset.'
printf 'ro.vendor.hyos.face_dev\0' | dd of="$model" bs=1 seek=$model_offset conv=notrunc status=none
cmp -s <(dd if="$model" bs=1 skip=$model_offset count=24 status=none) <(printf 'ro.vendor.hyos.face_dev\0') ||
    fail 'libsecfr_model.so: the property name was not replaced.'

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

bash "$ROOT/scripts/seccam_build.sh" "$HYOS_DEVICE" --port-dir "$port" >&2
seccam="$HYOS_OUT_DIR/seccam/$HYOS_DEVICE/current"
install -m 0644 -- "$seccam/vendor/lib64/libhyos_secure_camera.so" "$out/lib64/"
for f in ORIGIN.txt NOTICE; do
    [[ ! -f $seccam/$f ]] || install -m 0644 -- "$seccam/$f" "$out/etc/hyos_face/seccam-$f"
done
printf -- '- Face unlock: HyOS990 face HAL over the Samsung engine (%s) and the secure camera provider installed.\n' \
    "$(sed -n 's/^VERSION=//p' "$blobs/device-blob.conf")" >&2
